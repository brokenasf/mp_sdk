#pragma once

#include <cstddef>

namespace mp::windows {

bool make_log_path(const wchar_t* directory, const wchar_t* filename, wchar_t* path, std::size_t capacity);
bool start_log(const wchar_t* directory);
void stop_log();

}
