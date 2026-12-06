// filter: reads raw log lines from stdin and prints only the ones where FIELD OP VALUE is true.
//
// usage:  ./filter FIELD [OP] VALUE
//   FIELD: ip | time | method | path | status | bytes | latency
//   OP:    =  !=  <  <=  >  >=      (or the words eq ne lt le gt ge). Defaults to =
//   VALUE: what to compare against
//
// examples:
//   ./filter status 500 < data/small.log
//   ./filter status ge 500 < data/small.log             # words need no quoting
//   ./filter status '>=' 500 < data/small.log           # symbols MUST be quoted: an unquoted > is a shell redirect
//   ./filter latency '>' 1.0 < data/small.log
//   ./filter status ge 500 < data/small.log | ./filter method POST     # output is still raw log lines, so filters chain

#include "LogEntry.hh"

#include <array>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

namespace
{

    struct FieldName
    {
        std::string_view name;
        maroof::Field field;
    };

    constexpr std::array<FieldName, 7> field_names {{
        { "ip",      maroof::Field::ip },
        { "time",    maroof::Field::time },
        { "method",  maroof::Field::method },
        { "path",    maroof::Field::path },
        { "status",  maroof::Field::status },
        { "bytes",   maroof::Field::bytes },
        { "latency", maroof::Field::latency },
    }};

    std::optional<maroof::Field> parse_field(std::string_view name)
    {
        for (const FieldName& candidate : field_names)
        {
            if (candidate.name == name)
            {
                return candidate.field;
            }
        }
        return std::nullopt;
    }

    std::optional<maroof::Op> parse_op(std::string_view text)
    {
        if (text == "=" || text == "==" || text == "eq") return maroof::Op::eq;
        if (text == "!=" || text == "ne") return maroof::Op::ne;
        if (text == "<"  || text == "lt") return maroof::Op::lt;
        if (text == "<=" || text == "le") return maroof::Op::le;
        if (text == ">"  || text == "gt") return maroof::Op::gt;
        if (text == ">=" || text == "ge") return maroof::Op::ge;
        return std::nullopt;
    }

    // ip, method and path are text; everything else is a number
    bool is_numeric(maroof::Field field)
    {
        return field != maroof::Field::ip
            && field != maroof::Field::method
            && field != maroof::Field::path;
    }

    int usage()
    {
        std::cerr << "usage: filter FIELD [OP] VALUE   (reads log lines from stdin)\n"
                  << "  FIELD: ip | time | method | path | status | bytes | latency\n"
                  << "  OP:    =  !=  <  <=  >  >=   (or eq ne lt le gt ge), default =\n"
                  << "  e.g.   filter status ge 500 < data/small.log\n";
        return 2;
    }

}

int main(int argc, char* argv[])
{

    if (argc != 3 && argc != 4)
    {
        return usage();
    }

    // ---- build the condition from the command line ----
    maroof::Condition condition {};
    std::string_view value { argv[argc - 1] };

    std::optional<maroof::Field> field { parse_field(argv[1]) };
    if (!field)
    {
        std::cerr << "filter: unknown field '" << argv[1] << "'\n";
        return usage();
    }
    condition.field = *field;

    if (argc == 4)
    {
        std::optional<maroof::Op> op { parse_op(argv[2]) };
        if (!op)
        {
            std::cerr << "filter: unknown operator '" << argv[2] << "'\n";
            return usage();
        }
        condition.op = *op;
    }
    else
    {
        condition.op = maroof::Op::eq;
    }

    if (is_numeric(condition.field))
    {
        if (!parse_number(value, condition.number))
        {
            std::cerr << "filter: '" << value << "' is not a number, but " << argv[1] << " is numeric\n";
            return 2;
        }
    }
    else
    {
        condition.text = value;
    }

    // ---- filter stdin ----
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);

    std::string line;
    size_t total { 0 }, kept { 0 }, skipped { 0 };

    while (std::getline(std::cin, line))
    {
        ++total;

        std::optional<maroof::LogEntry> entry { maroof::parse(line) };
        if (!entry)
        {
            ++skipped;      // not a valid log line; count it instead of killing the whole run
            continue;
        }

        if (maroof::matches(*entry, condition))
        {
            ++kept;
            std::cout << line << '\n';   // the original line, so the output is still a valid log
        }
    }

    std::cerr << "filter: kept " << kept << " of " << total << " lines";
    if (skipped > 0)
    {
        std::cerr << " (" << skipped << " unparseable, skipped)";
    }
    std::cerr << '\n';

    return 0;

}