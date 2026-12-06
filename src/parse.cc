#include "LogEntry.hh"

#include <iostream>
#include <optional>
#include <string>

int main()
{

    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);

    std::string line;
    size_t parsed { 0 }, skipped { 0 };

    while (std::getline(std::cin, line))
    {
        std::optional<maroof::LogEntry> entry { maroof::parse(line) };
        if (!entry)
        {
            ++skipped;
            std::cerr << "couldn't parse: " << line << '\n';
            continue;
        }

        ++parsed;
        std::cout << *entry << '\n';
    }

    std::cerr << "parsed " << parsed << " lines, skipped " << skipped << '\n';

}