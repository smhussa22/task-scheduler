// topk: reads "value<TAB>count" lines from stdin (count's output) and prints the k biggest, biggest first.
//
// usage:  ./topk K
//
// examples:
//   ./count ip < data/small.log | ./topk 10
//   ./filter status ge 500 < data/small.log | ./count path | ./topk 5
//
// How it works: instead of sorting everything (O(n log n)), keep a min-heap of at most k items.
// The heap's top() is the SMALLEST of the k biggest seen so far. A new line only gets in if it
// beats that one, which kicks the smallest out. That's O(n log k).

#include <charconv>
#include <cstdint>
#include <functional>
#include <iostream>
#include <queue>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{

    using Item = std::pair<std::uint64_t, std::string>;   // (count, value)

    // min-heap: the smallest (count, value) is always at top(), so it's the first to be kicked out
    using MinHeap = std::priority_queue<Item, std::vector<Item>, std::greater<Item>>;

    // parses the whole view as a number; false if it has anything else in it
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

    int usage()
    {
        std::cerr << "usage: topk K      (reads \"value<TAB>count\" lines from stdin)\n"
                  << "  e.g. count ip < data/small.log | topk 10\n";
        return 2;
    }

}

int main(int argc, char* argv[])
{

    if (argc != 2)
    {
        return usage();
    }

    std::size_t k {};
    if (!parse_number(argv[1], k) || k == 0)
    {
        std::cerr << "topk: K must be a positive whole number, got '" << argv[1] << "'\n";
        return usage();
    }

    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);

    MinHeap heap;
    std::string line;
    std::size_t total { 0 }, skipped { 0 };

    while (std::getline(std::cin, line))
    {
        ++total;

        // the value might contain spaces, but never a tab, so split on the LAST tab
        std::size_t tab { line.rfind('\t') };
        if (tab == std::string::npos)
        {
            ++skipped;
            continue;
        }

        std::uint64_t count {};
        if (!parse_number(std::string_view { line }.substr(tab + 1), count))
        {
            ++skipped;
            continue;
        }

        if (heap.size() < k)
        {
            heap.emplace(count, line.substr(0, tab));
        }
        else if (count > heap.top().first)      // bigger than the smallest we're keeping?
        {
            heap.pop();                         // kick the smallest out...
            heap.emplace(count, line.substr(0, tab));   // ...and let this one in
        }
    }

    // the heap pops smallest first, so collect and print in reverse to get biggest first
    std::vector<Item> result;
    result.reserve(heap.size());
    while (!heap.empty())
    {
        result.push_back(heap.top());
        heap.pop();
    }

    for (auto it { result.rbegin() }; it != result.rend(); ++it)
    {
        std::cout << it->second << '\t' << it->first << '\n';
    }

    std::cerr << "topk: read " << total << " lines, kept top " << result.size();
    if (skipped > 0)
    {
        std::cerr << " (" << skipped << " malformed, skipped)";
    }
    std::cerr << '\n';

    return 0;

}