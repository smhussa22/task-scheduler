#include "LogEntry.hh"

#include <fstream>
#include <iostream>
#include <optional>

int main()
{

    std::ifstream log { "../data/small.log" };
    if (!log)
    {
        std::cerr << "couldn't open file";
        return 1;
    }

    std::string line{};
    while (std::getline(log, line))
    {
        std::optional<maroof::LogEntry> entry { maroof::parse(line) };
        if (!entry)
        {
            std::cerr << "couldn't parse: " << line;
            return 1;
        }
        std::cout << *entry << '\n'; 
        
    }

}