// SPDX-License-Identifier: GPL-3.0-or-later
#include "recovery.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <memory>

#include <esp_app_desc.h>
#include <esp_attr.h>
#include <esp_core_dump.h>
#include <esp_image_format.h>
#include <esp_log.h>
#include <esp_ota_ops.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "storage.h"

namespace recovery {

namespace {

constexpr const char *kTag = "recovery";
constexpr const char *kKept = "kept";   // the checksum of the firmware that the user has kept
constexpr const char *kTried = "tried"; // the checksum of the firmware on trial
constexpr const char *kStarts = "starts";
constexpr const char *kCrashed = "crashed"; // the checksum of the firmware that the add-on left because it kept crashing
#ifdef HRU_QEMU
constexpr int kTrialSeconds = 60;
#else
constexpr int kTrialSeconds = 15 * 60;
#endif
constexpr uint32_t kTrialStarts = 3;
constexpr uint32_t kSafeModeCrashes = 3;
constexpr uint32_t kTooManyCrashes = 6;
constexpr int64_t kStable = 5 * 60 * 1000000LL;

// Survives a restart, but not a power cut.
constexpr uint32_t kMagic = 0x48525533;
RTC_NOINIT_ATTR uint32_t magic, crashes, unsavedStarts;

bool trial = false;
bool rollback = false;

enum class Image { Unchecked, Works, Broken };
std::atomic<Image> otherImage{Image::Unchecked};

std::string checksum(const esp_app_desc_t &app = *esp_app_get_description()) {
	char text[17];
	for (int i = 0; i < 8; i++)
		snprintf(text + 2 * i, 3, "%02x", app.app_elf_sha256[i]);
	return text;
}

bool isCrash(esp_reset_reason_t reason) {
	return reason == ESP_RST_PANIC || reason == ESP_RST_INT_WDT || reason == ESP_RST_TASK_WDT || reason == ESP_RST_WDT;
}

void restartNow() {
	vTaskDelay(pdMS_TO_TICKS(100));
	esp_restart();
}

const esp_partition_t *other() { return esp_ota_get_next_update_partition(nullptr); }

// Whether the add-on left the firmware in the other partition because it kept crashing.
bool hasOtherCrashed() {
	esp_app_desc_t app;
	return other() && esp_ota_get_partition_description(other(), &app) == ESP_OK && storage::text(kCrashed) == checksum(app);
}

// This firmware works after all, so a later trial may go back to it.
void forgetOwnCrashes() {
	if (storage::text(kCrashed) == checksum())
		storage::remove(kCrashed);
}

void startTimer(const char *name, int64_t us, esp_timer_cb_t callback) {
	esp_timer_create_args_t args = {};
	args.callback = callback;
	args.name = name;
	esp_timer_handle_t timer;
	if (esp_timer_create(&args, &timer) == ESP_OK)
		esp_timer_start_once(timer, us);
}

// Tells where the crash was. Decode the addresses with the firmware.elf of the version that crashed.
void logCrash() {
	const auto summary = std::make_unique<esp_core_dump_summary_t>(); // too large for the stack
	if (esp_core_dump_get_summary(summary.get()) != ESP_OK) {
		ESP_LOGE(kTag, "the crash left no information");
		return;
	}
	std::string calls;
	for (uint32_t i = 0; i < summary->exc_bt_info.depth && i < 16; i++) {
		char text[12];
		snprintf(text, sizeof text, " %08x", static_cast<unsigned>(summary->exc_bt_info.bt[i]));
		calls += text;
	}
	ESP_LOGE(kTag, "crash in task %s of firmware %.9s, at%s", summary->exc_task, reinterpret_cast<const char *>(summary->app_elf_sha256), calls.c_str());
}

void checkTrial() {
	const std::string own = checksum();
	trial = storage::text(kKept) != own;
	if (!trial)
		return;
	if (hasOtherCrashed()) {
		// Without this, the add-on would go back to that firmware after the trial, and so on.
		ESP_LOGE(kTag, "the other firmware kept crashing, so this one stays");
		keep();
		return;
	}
	uint32_t starts = 1;
	if (storage::text(kTried) == own)
		starts = storage::number(kStarts).value_or(0) + 1;
	else
		unsavedStarts = 0;
	storage::setNumber(kStarts, starts);
	storage::setText(kTried, own);
	// Also count in RAM, in case the storage doesn't work.
	starts = std::max(starts, ++unsavedStarts);
	ESP_LOGW(kTag, "firmware on trial, start %u of %u", static_cast<unsigned>(starts), static_cast<unsigned>(kTrialStarts));
	if (starts > kTrialStarts)
		startPrevious();
	startTimer("trial", kTrialSeconds * 1000000LL, [](void *) {
		if (trial) {
			ESP_LOGE(kTag, "nobody has kept this firmware");
			startPrevious();
		}
	});
}

} // namespace

void begin() {
	const esp_reset_reason_t reason = esp_reset_reason();
	if (magic != kMagic || reason == ESP_RST_POWERON) {
		magic = kMagic;
		crashes = unsavedStarts = 0;
	}
	crashes = isCrash(reason) ? crashes + 1 : 0;
	esp_ota_img_states_t state;
	rollback = esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) == ESP_OK && state == ESP_OTA_IMG_PENDING_VERIFY;

	storage::begin();
	const esp_app_desc_t *app = esp_app_get_description();
	ESP_LOGW(kTag, "%s %s, started after: %s, crashes in a row: %u", app->project_name, app->version, resetReason(), static_cast<unsigned>(crashes));
	if (isCrash(reason))
		logCrash();
	checkTrial();
	// The bootloader also waits for a sign from a firmware that the user kept earlier. Without it, the next start is of the
	// firmware that the add-on has just left, and an update is impossible until then.
	if (rollback && !trial)
		esp_ota_mark_app_valid_cancel_rollback();
	if (crashes >= kTooManyCrashes) {
		crashes = 0;
		storage::setText(kCrashed, checksum());
		startPrevious();
		storage::remove(kCrashed); // there is no other firmware, so this one goes on
	}
	startTimer("stable", kStable, [](void *) {
		crashes = 0;
		forgetOwnCrashes();
	});
}

bool isTrial() { return trial; }

int trialSecondsLeft() {
	return trial ? std::max<int>(0, kTrialSeconds - static_cast<int>(esp_timer_get_time() / 1000000)) : 0;
}

void keep() {
	if (!storage::setText(kKept, checksum()))
		ESP_LOGE(kTag, "can't remember that this firmware stays, so the next start is a trial again");
	trial = false;
	unsavedStarts = 0;
	forgetOwnCrashes();
	esp_ota_mark_app_valid_cancel_rollback();
	ESP_LOGW(kTag, "firmware kept");
}

std::string previousFirmware() {
	esp_app_desc_t app;
	if (!other() || esp_ota_get_partition_description(other(), &app) != ESP_OK)
		return "";
	// The description is at the start, so an upload that stopped halfway has one too.
	if (otherImage == Image::Unchecked) {
		const esp_partition_pos_t position = {other()->address, other()->size};
		esp_image_metadata_t data;
		otherImage = esp_image_verify(ESP_IMAGE_VERIFY_SILENT, &position, &data) == ESP_OK ? Image::Works : Image::Broken;
	}
	if (otherImage != Image::Works)
		return "";
	return std::string(app.project_name, strnlen(app.project_name, sizeof app.project_name)) + " " +
		   std::string(app.version, strnlen(app.version, sizeof app.version)) + ", built " +
		   std::string(app.date, strnlen(app.date, sizeof app.date));
}

void checkPreviousAgain() { otherImage = Image::Unchecked; }

void startPrevious() {
	// This also verifies the whole image.
	const esp_err_t result = other() ? esp_ota_set_boot_partition(other()) : ESP_ERR_NOT_FOUND;
	if (result != ESP_OK) {
		ESP_LOGE(kTag, "can't go back to the previous firmware: %s", esp_err_to_name(result));
		return;
	}
	// So that this firmware gets a new trial if somebody starts it again.
	storage::remove(kTried);
	ESP_LOGW(kTag, "starting the previous firmware");
	restartNow();
}

void clearSettings() {
	if (!storage::removeAllExcept({kKept, kTried, kStarts, kCrashed}))
		ESP_LOGE(kTag, "some settings are still there");
	restart();
}

void restart() {
	// The bootloader would take this restart for a failure. The trial goes on without its help.
	if (trial)
		esp_ota_mark_app_valid_cancel_rollback();
	restartNow();
}

bool isSafeMode() { return crashes >= kSafeModeCrashes; }
bool bootloaderCanRollBack() { return rollback; }

const char *resetReason() {
	switch (esp_reset_reason()) {
	case ESP_RST_POWERON: return "power on";
	case ESP_RST_SW: return "restart";
	case ESP_RST_PANIC: return "crash";
	case ESP_RST_INT_WDT: return "interrupt watchdog";
	case ESP_RST_TASK_WDT: return "task watchdog";
	case ESP_RST_WDT: return "watchdog";
	case ESP_RST_BROWNOUT: return "low voltage";
	default: return "other";
	}
}

} // namespace recovery
