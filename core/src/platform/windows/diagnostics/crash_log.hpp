#pragma once

namespace mp::windows {

bool start_crash_reporting(const wchar_t* directory);
bool stop_crash_reporting();

}
