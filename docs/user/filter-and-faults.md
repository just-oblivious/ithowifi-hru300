# Reset the filter warning and the fault history

The unit counts the days since the filter was last cleaned or replaced. It shows `W01` when the filter needs cleaning and `W02` when it needs replacing.

**Warning:** You can't undo a reset. Each **Filter cleaned** adds one to the number of cleanings, and the unit uses that number to decide when the filter needs replacing.

You can reset the filter warning on the main screen of the add-on's page. For Home Assistant or MQTT, and to clear the faults, first [connect the add-on to MQTT](mqtt.md).

## Reset the filter warning

1. Clean or replace the filter.
2. Open the add-on's page, or the device **HRU 300** in Home Assistant.
3. If you cleaned the filter, press **Filter cleaned**. If you replaced it, press **Filter replaced**.

The filter warning then goes away. If it stays on after **Filter cleaned**, the unit wants a new filter, and only **Filter replaced** ends the warning.

## Clear the faults

**Clear fault counts** sets the number of times that each fault occurred to 0. **Clear fault history** empties the list of the latest faults. Neither ends a fault that is still there. Home Assistant hides both buttons at first.

## Use MQTT

| Topic | Message | Effect |
|---|---|---|
| `hru300/filter/set` | `cleaned` | sets the filter days to 0 and adds one cleaning |
| `hru300/filter/set` | `replaced` | sets the filter days and the cleanings to 0 |
| `hru300/faults/set` | `clear_counters` | sets the fault counts to 0 |
| `hru300/faults/set` | `clear_history` | empties the fault history |

The outcome arrives on `hru300/result`. If it is `not_confirmed`, look at the counters in `hru300/status` before you send the message again. Don't set the retain flag of a message, because a broker sends a retained message again at each new connection.
