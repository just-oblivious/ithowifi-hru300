// SPDX-License-Identifier: GPL-3.0-or-later
// Keeps the add-on going when the memory is almost full. An allocation that fails would otherwise restart it, and the network takes
// memory for everything that comes in.
#pragma once

namespace memory {

// Before the first allocation. From then on, a task whose allocation fails waits up to 30 s for memory.
void begin();

// The task that calls this never waits. The bus task must not, because a message that it sends too late can overwrite a setting of
// the fan. For that task, an allocation that fails still restarts the add-on.
void neverWait();

// Whether to refuse work that needs memory, or to put it off. Normal use leaves 60 kB or more. This never lasts longer than 30 s, or
// memory in many small pieces could lock everyone out until someone cuts the power.
bool isLow();

} // namespace memory
