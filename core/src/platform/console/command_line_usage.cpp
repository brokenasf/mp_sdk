#include <mp/shared/console/command_line_usage.hpp>

#include <ostream>

namespace mp {

CommandLineUsage::CommandLineUsage(std::string_view command,
                                   std::initializer_list<std::string_view> arguments)
    : text_("Usage: ")
{
    text_.append(command);
    for (const auto argument : arguments) {
        text_.push_back(' ');
        text_.append(argument);
    }
}

void CommandLineUsage::print(std::ostream& output) const
{
    output << text_ << '\n';
}

}
