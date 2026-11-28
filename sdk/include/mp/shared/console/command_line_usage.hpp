#pragma once

#include <initializer_list>
#include <iosfwd>
#include <string>
#include <string_view>

namespace mp {

class CommandLineUsage {
public:
    CommandLineUsage(std::string_view command,
                     std::initializer_list<std::string_view> arguments);
    void print(std::ostream& output) const;

private:
    std::string text_;
};

}
