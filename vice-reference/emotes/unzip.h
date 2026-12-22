// Just enough of ZIP for one archive whose SHA-256 is known: stored and deflated entries, no ZIP64, no encryption.
#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace unzip {

class Inflater {
public:
    // Fills `out` exactly; false for anything else.
    bool run(const uint8_t* in, size_t size, std::vector<uint8_t>& out) {
        in_ = in; end_ = in + size; hold_ = 0; count_ = 0;
        out_ = out.data(); size_ = out.size(); at_ = 0;
        for (bool last = false; !last;) {
            fill();
            last = take(1);
            const unsigned kind = take(2);
            if (count_ < 0 || !(kind == 0 ? stored() : kind == 1 ? fixed() : kind == 2 && dynamic())) return false;
        }
        return at_ == size_;
    }

private:
    struct Codes {
        std::array<uint16_t, 16> count;
        std::array<uint16_t, 288> symbol;
        std::array<uint16_t, 1024> quick; // the next 10 bits -> symbol * 16 + length; 0: a longer code

        bool build(const uint8_t* lengths, int n) {
            count = {};
            quick = {};
            for (int i = 0; i < n; ++i) ++count[lengths[i]];
            count[0] = 0;
            std::array<uint16_t, 16> next{}, place{};
            int left = 1;
            for (int length = 1; length < 16; ++length) {
                left = left * 2 - count[length];
                if (left < 0) return false; // more codes than fit
                next[length] = static_cast<uint16_t>((next[length - 1] + count[length - 1]) << 1);
                place[length] = static_cast<uint16_t>(place[length - 1] + count[length - 1]);
            }
            for (int i = 0; i < n; ++i) {
                const int length = lengths[i];
                if (!length) continue;
                symbol[place[length]++] = static_cast<uint16_t>(i);
                const unsigned code = next[length]++;
                if (length > 10) continue;
                unsigned turned = 0; // codes come with their first bit lowest
                for (int bit = 0; bit < length; ++bit) turned |= (code >> bit & 1) << (length - 1 - bit);
                for (; turned < quick.size(); turned += 1u << length) quick[turned] = static_cast<uint16_t>(i << 4 | length);
            }
            return true;
        }
    };

    void fill() {
        while (count_ <= 56 && in_ < end_) {
            hold_ |= static_cast<uint64_t>(*in_++) << count_;
            count_ += 8;
        }
    }
    void drop(int bits) { hold_ >>= bits; count_ -= bits; } // below zero: read past the end
    unsigned take(int bits) {
        const unsigned value = static_cast<unsigned>(hold_ & ((1ull << bits) - 1));
        drop(bits);
        return value;
    }
    int symbol(const Codes& codes) {
        if (const unsigned quick = codes.quick[hold_ & 1023]) {
            drop(quick & 15);
            return quick >> 4;
        }
        int code = 0, first = 0, index = 0;
        for (int length = 1; length < 16; ++length) {
            code |= static_cast<int>(hold_ >> (length - 1) & 1);
            const int here = codes.count[length];
            if (code - here < first) {
                drop(length);
                return codes.symbol[index + code - first];
            }
            index += here;
            first = (first + here) << 1;
            code <<= 1;
        }
        return -1;
    }
    bool stored() {
        drop(count_ & 7);
        fill();
        const unsigned length = take(16), check = take(16);
        if (count_ < 0 || (length ^ check) != 0xFFFF) return false;
        in_ -= count_ / 8;
        hold_ = 0;
        count_ = 0;
        if (static_cast<size_t>(end_ - in_) < length || size_ - at_ < length) return false;
        if (length) std::memcpy(out_ + at_, in_, length);
        in_ += length;
        at_ += length;
        return true;
    }
    bool fixed() {
        uint8_t lengths[288];
        for (int i = 0; i < 288; ++i) lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
        if (!literals_.build(lengths, 288)) return false;
        std::memset(lengths, 5, 30);
        return distances_.build(lengths, 30) && codes();
    }
    bool dynamic() {
        static constexpr uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
        const int literals = take(5) + 257, distances = take(5) + 1, given = take(4) + 4;
        if (literals > 286 || distances > 30) return false;
        uint8_t lengths[320]{};
        for (int i = 0; i < given; ++i) {
            fill();
            lengths[order[i]] = static_cast<uint8_t>(take(3));
        }
        if (count_ < 0 || !literals_.build(lengths, 19)) return false;
        std::memset(lengths, 0, 19);
        for (int i = 0; i < literals + distances;) {
            fill();
            const int what = symbol(literals_);
            if (what < 0 || count_ < 0) return false;
            if (what < 16) { lengths[i++] = static_cast<uint8_t>(what); continue; }
            if (what == 16 && !i) return false;
            const uint8_t value = what == 16 ? lengths[i - 1] : 0;
            int times = what == 16 ? 3 + take(2) : what == 17 ? 3 + take(3) : 11 + take(7);
            if (count_ < 0 || i + times > literals + distances) return false;
            while (times--) lengths[i++] = value;
        }
        uint8_t far_lengths[30];
        std::memcpy(far_lengths, lengths + literals, distances);
        return lengths[256] && literals_.build(lengths, literals) && distances_.build(far_lengths, distances) && codes();
    }
    bool codes() {
        static constexpr uint16_t length_base[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
        static constexpr uint8_t length_more[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
        static constexpr uint16_t far_base[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
        static constexpr uint8_t far_more[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
        for (;;) {
            fill(); // enough for a length, a distance and their extra bits (48)
            const int what = symbol(literals_);
            if (what < 0 || count_ < 0) return false;
            if (what < 256) {
                if (at_ == size_) return false;
                out_[at_++] = static_cast<uint8_t>(what);
                continue;
            }
            if (what == 256) return true;
            if (what > 285) return false;
            const size_t length = length_base[what - 257] + take(length_more[what - 257]);
            const int near_by = symbol(distances_);
            if (near_by < 0 || near_by > 29) return false;
            const size_t back = far_base[near_by] + take(far_more[near_by]);
            if (count_ < 0 || back > at_ || length > size_ - at_) return false;
            for (size_t i = 0; i < length; ++i) out_[at_ + i] = out_[at_ + i - back]; // may overlap itself
            at_ += length;
        }
    }

    const uint8_t* in_ = nullptr;
    const uint8_t* end_ = nullptr;
    uint64_t hold_ = 0;
    int count_ = 0;
    uint8_t* out_ = nullptr;
    size_t size_ = 0, at_ = 0;
    Codes literals_, distances_;
};

inline uint32_t crc32(const uint8_t* data, size_t size) {
    static const auto table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ c >> 1 : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    uint32_t c = ~0u;
    for (size_t i = 0; i < size; ++i) c = table[(c ^ data[i]) & 255] ^ c >> 8;
    return ~c;
}

struct Entry { std::string name; uint32_t method, crc; uint64_t packed, size, at; };

class Archive {
public:
    bool open(const uint8_t* data, size_t size) {
        data_ = data;
        size_ = size;
        entries.clear();
        if (size < 22) return false;
        size_t end = size - 22;
        const size_t lowest = end > 65535 ? end - 65535 : 0;
        while (number(end, 4) != 0x06054B50)
            if (end-- == lowest) return false;
        const auto count = number(end + 10, 2);
        size_t at = number(end + 16, 4);
        for (uint32_t i = 0; i < count; ++i) {
            if (at > size || size - at < 46 || number(at, 4) != 0x02014B50) return false;
            const size_t name = number(at + 28, 2);
            if (size - at - 46 < name) return false;
            entries.push_back({std::string(reinterpret_cast<const char*>(data + at + 46), name), number(at + 10, 2),
                               number(at + 16, 4), number(at + 20, 4), number(at + 24, 4), number(at + 42, 4)});
            at += 46 + name + number(at + 30, 2) + number(at + 32, 2);
        }
        return true;
    }
    bool read(const Entry& entry, std::vector<uint8_t>& out) {
        constexpr uint64_t largest = 256u << 20;
        if (entry.size > largest || entry.at > size_ || size_ - entry.at < 30 || number(entry.at, 4) != 0x04034B50) return false;
        const uint64_t from = entry.at + 30 + number(entry.at + 26, 2) + number(entry.at + 28, 2);
        if (from > size_ || size_ - from < entry.packed) return false;
        out.resize(entry.size);
        if (entry.method == 0) {
            if (entry.packed != entry.size) return false;
            if (entry.size) std::memcpy(out.data(), data_ + from, entry.size);
        } else if (entry.method != 8 || !inflater_.run(data_ + from, entry.packed, out)) {
            return false;
        }
        return crc32(out.data(), out.size()) == entry.crc;
    }
    std::vector<Entry> entries;

private:
    uint32_t number(size_t at, int bytes) const {
        uint32_t value = 0;
        for (int i = 0; i < bytes; ++i) value |= static_cast<uint32_t>(data_[at + i]) << 8 * i;
        return value;
    }
    const uint8_t* data_ = nullptr;
    size_t size_ = 0;
    Inflater inflater_;
};

} // namespace unzip
