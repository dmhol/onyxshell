#pragma once
#include <switch.h>

namespace bridge {
// Account saves only. All files stay on the console.
bool startSave(u64 game, AccountUid user, bool restore);
bool saveBusy();
int finishSave(bool wait = false);
}
