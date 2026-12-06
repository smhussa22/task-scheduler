#ifndef LOG_ENTRY_HH
#define LOG_ENTRY_HH

#include <netinet/in.h>
#include <arpa/inet.h>

#include <string>
#include <cstdint>
#include <ctime>
#include <optional>
#include <string_view>
#include <cstring>
#include <charconv>
#include <iostream>
#include <concepts>
#include <unordered_map>

// represents a log in combined log format
// IP - - [dd/Mon/yyyy:HH:MM:SS -0500] "METHOD /path HTTP/1.1" STATUS BYTES "REFERRER" "USER-AGENT" LATENCY
namespace maroof
{
    struct LogEntry
    {

        ::in_addr ipv4_address {};
        std::time_t time {}; // time at which the request was received by the web server; also we ignore timeozne offset.
        std::string request_method {};
        std::string request_path {};
        std::string request_protocol {};
        std::uint16_t status {};
        std::uint64_t object_size {};
        std::string referrer {}; // site that the client reports being referred from
        std::string user_agent {}; // user agent http request header
        double latency {}; // time in seconds the server spent handling that request

        friend std::ostream& operator<<(std::ostream& os, const LogEntry& entry)
        {
            char ip[INET_ADDRSTRLEN];
        ::inet_ntop(AF_INET, &entry.ipv4_address, ip, sizeof(ip));

        return os << ip << '\t' << entry.time << '\t' << entry.request_method << '\t' << entry.request_path << '\t'
                  << entry.request_protocol << '\t' << entry.status << '\t' << entry.object_size << '\t' << entry.referrer << '\t'
                  << entry.user_agent << '\t' << entry.latency;
        }

    };

    // which field of a LogEntry to look at
    enum class Field { ip, time, method, path, status, bytes, latency };

    // how to compare it
    enum class Op { eq, ne, lt, le, gt, ge };

    // "field op value", e.g. status >= 500.
    // number is used by time, status, bytes and latency. text is used by ip, method and path.
    struct Condition
    {

        Field field {};
        Op op {};
        double number {};
        std::string text {};

    };

}

namespace
{

    std::optional<::in_addr> _ipv4_to_in_addr(std::string_view ipv4_view)
    {

        ::in_addr addr {};

        char buffer[INET_ADDRSTRLEN];
        if (ipv4_view.size() >= sizeof(buffer))
        {
            return std::nullopt; // too big for an ipv4 address
        }

        std::memcpy(buffer, ipv4_view.data(), ipv4_view.size());
        buffer[ipv4_view.size()] = '\0';

        int status { ::inet_pton(AF_INET, buffer, &addr) };

        if (status != 1)
        {
            return std::nullopt;
        }

        return addr;
    }

    // parses the whole view as a number (int, uint64_t, double...); false if it has anything else in it
    template <typename T>
    bool parse_number(std::string_view text, T& out)
    {
        if (text.empty())
        {
            return false;
        }
        const char* end { text.data() + text.size() };
        auto [ptr, ec] { std::from_chars(text.data(), end, out) };
        return ec == std::errc{} && ptr == end;
    }

    // "Jan".."Dec" -> 0..11, or -1 if it isn't a month
    int month_index(std::string_view name)
    {
        constexpr std::string_view months[] {
            "Jan", "Feb", "Mar", "Apr", "May", "Jun",
            "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
        };
        for (int i { 0 }; i < 12; ++i)
        {
            if (months[i] == name)
            {
                return i;
            }
        }
        return -1;
    }

    // expects "dd/Mon/yyyy:HH:MM:SS" (anything after it, like " -0500", is ignored)
    std::optional<std::time_t> _date_and_time_to_time_t(std::string_view s)
    {
        if (s.size() < 20 || s[2] != '/' || s[6] != '/'
            || s[11] != ':' || s[14] != ':' || s[17] != ':')
        {
            return std::nullopt;
        }

        int day {}, year {}, hours {}, minutes {}, seconds {};
        int month { month_index(s.substr(3, 3)) };

        if (month < 0
            || !parse_number(s.substr(0, 2), day)
            || !parse_number(s.substr(7, 4), year)
            || !parse_number(s.substr(12, 2), hours)
            || !parse_number(s.substr(15, 2), minutes)
            || !parse_number(s.substr(18, 2), seconds))
        {
            return std::nullopt;
        }

        if (day < 1 || day > 31 || hours > 23 || minutes > 59 || seconds > 60)
        {
            return std::nullopt;
        }

        std::tm tm {};
        tm.tm_mday = day;
        tm.tm_mon = month;         // 0-11
        tm.tm_year = year - 1900;  // years since 1900
        tm.tm_hour = hours;
        tm.tm_min = minutes;
        tm.tm_sec = seconds;

        return ::timegm(&tm);      // treats tm as UTC; the log's offset is ignored
    }

    // returns the text between the next pair of double quotes, and moves s past the closing quote.
    std::optional<std::string_view> _next_quoted(std::string_view& s)
    {
        size_t open { s.find('"') };
        if (open == std::string_view::npos)
        {
            return std::nullopt;
        }

        size_t close { s.find('"', open + 1) };
        if (close == std::string_view::npos)
        {
            return std::nullopt;
        }

        std::string_view inside { s.substr(open + 1, close - open - 1) };
        s.remove_prefix(close + 1);
        return inside;
    }

    // skips leading spaces, returns everything up to the next space, and moves s past it.
    // returns an empty view if there is nothing left.
    std::string_view _next_token(std::string_view& s)
    {
        size_t start { s.find_first_not_of(' ') };
        if (start == std::string_view::npos)
        {
            s = {};
            return {};
        }
        s.remove_prefix(start);

        size_t end { s.find(' ') };
        std::string_view token { s.substr(0, end) };
        s.remove_prefix(end == std::string_view::npos ? s.size() : end);
        return token;
    }

    // applies a comparison operator to two values of the same type.
    // only for double (time, status, bytes, latency) and std::string (ip, method, path).
    // returns true when "left op right" holds, e.g. _compare(Op::ge, 503.0, 500.0) is true.
    // note: == and != on doubles are only reliable for whole numbers (status, bytes), not latency.
    template <typename T> requires std::same_as<T, double> || std::same_as<T, std::string>
    auto _compare(maroof::Op op, const T& left, const T& right) -> bool
    {

        switch (op)
        {

            case maroof::Op::eq: return left == right;
            case maroof::Op::ne: return left != right;
            case maroof::Op::lt: return left < right;
            case maroof::Op::le: return left <= right;
            case maroof::Op::gt: return left > right;
            case maroof::Op::ge: return left >= right;

        }

        return false;

    }

}

namespace maroof
{

    // parses a single string from a log file and returns a log entry struct, or nullopt if it could not be parsed.
    inline std::optional<LogEntry> parse(std::string_view log_entry)
    {

        LogEntry entry {};

        size_t space {log_entry.find(' ')};
        if (space == std::string_view::npos)
        {
            return std::nullopt;
        }

        std::string ipv4_addr_string {log_entry.substr(0, space)};
        std::optional<::in_addr> convert_to_ipv4 {_ipv4_to_in_addr(ipv4_addr_string) };
        if (!convert_to_ipv4)
        {
            return std::nullopt;
        }
        entry.ipv4_address = *convert_to_ipv4;

        size_t bracket_1 {log_entry.find('[')};
        if (bracket_1 == std::string_view::npos)
        {
            return std::nullopt;
        }

        size_t bracket_2 {log_entry.substr(bracket_1, log_entry.size() - bracket_1).find(']')};
        if (bracket_2 == std::string_view::npos)
        {
            return std::nullopt;
        }

        std::string date_and_time_string {log_entry.substr(bracket_1 + 1, bracket_2 - 1)};
        std::optional<std::time_t> convert_to_time_t {_date_and_time_to_time_t(date_and_time_string)};
        if (!convert_to_time_t)
        {
            return std::nullopt;
        }
        entry.time = *convert_to_time_t;

        log_entry.remove_prefix(bracket_1 + bracket_2 + 1);

        std::optional<std::string_view> request {_next_quoted(log_entry)};
        if (!request)
        {
            return std::nullopt;
        }

        size_t first_space {request->find(' ')};
        size_t last_space {request->rfind(' ')};
        if (first_space == std::string_view::npos || first_space == last_space)
        {
            return std::nullopt; // fewer than 3 parts
        }

        entry.request_method = request->substr(0, first_space);
        entry.request_path = request->substr(first_space + 1, last_space - first_space - 1);
        entry.request_protocol = request->substr(last_space + 1);

        // ---- status ----
        int status {};
        if (!parse_number(_next_token(log_entry), status) || status < 100 || status > 599)
        {
            return std::nullopt;
        }
        entry.status = static_cast<uint16_t>(status);

        std::string_view bytes_token {_next_token(log_entry)};
        if (bytes_token == "-")
        {
            entry.object_size = 0;
        }
        else if (!parse_number(bytes_token, entry.object_size))
        {
            return std::nullopt;
        }

        std::optional<std::string_view> referrer {_next_quoted(log_entry)};
        if (!referrer)
        {
            return std::nullopt;
        }
        entry.referrer = *referrer;

        std::optional<std::string_view> user_agent {_next_quoted(log_entry)};
        if (!user_agent)
        {
            return std::nullopt;
        }
        entry.user_agent = *user_agent;

        size_t first {log_entry.find_first_not_of(" \t\r\n")};
        size_t last {log_entry.find_last_not_of(" \t\r\n")};
        if (first == std::string_view::npos)
        {
            return std::nullopt;
        }

        if (!parse_number(log_entry.substr(first, last - first + 1), entry.latency))
        {
            return std::nullopt;
        }

        return entry;

    }

    // does this entry satisfy the condition? e.g. status >= 500, or method == "POST".
    inline bool matches(const LogEntry& entry, const Condition& condition)
    {

        switch (condition.field)
        {

            case Field::ip:
            {
                char ip[INET_ADDRSTRLEN];
                ::inet_ntop(AF_INET, &entry.ipv4_address, ip, sizeof(ip));
                return _compare(condition.op, std::string { ip }, condition.text);
            }
            case Field::time:
                return _compare(condition.op, static_cast<double>(entry.time), condition.number);
            case Field::method:
                return _compare(condition.op, entry.request_method, condition.text);
            case Field::path:
                return _compare(condition.op, entry.request_path, condition.text);
            case Field::status:
                return _compare(condition.op, static_cast<double>(entry.status), condition.number);
            case Field::bytes:
                return _compare(condition.op, static_cast<double>(entry.object_size), condition.number);
            case Field::latency:
                return _compare(condition.op, entry.latency, condition.number);

        }

        return false;

    }

    // counts how many times a value of a field appears in a log file
    // e.g. count how many times a status 200 appears in a log file.
    inline uint64_t count(std::istream& log_file_in, const Condition& condition)
    {
        uint64_t count { 0 };
        std::string line;
        while (std::getline(log_file_in, line))
        {
            std::optional<LogEntry> entry { parse(line) };
            if (entry && matches(*entry, condition))
            {
                ++count;
            }
        }
        return count;
    }

    // the entry's value for that field, as text. this is the key to count under
    inline std::string key_of(const LogEntry& entry, Field field)
    {

        switch (field)
        {

            case Field::ip:
            {
                char ip[INET_ADDRSTRLEN];
                ::inet_ntop(AF_INET, &entry.ipv4_address, ip, sizeof(ip));
                return ip;
            }

            case Field::time: return std::to_string(entry.time);
            case Field::method:  return entry.request_method;
            case Field::path: return entry.request_path;
            case Field::status: return std::to_string(entry.status);
            case Field::bytes: return std::to_string(entry.object_size);
            case Field::latency: return std::to_string(entry.latency);

        }

        return {};

    }

    // adds one entry to the tally: ++counts[value of field]. a value not seen before starts at 0.
    // counts is a map of vlaue of field -> number of times it appears, e.g. "404" -> 67
    inline void tally (std::unordered_map<std::string, uint64_t>& counts, const LogEntry& entry, Field field)
    {
        ++counts[key_of(entry, field)];
    }

}

#endif