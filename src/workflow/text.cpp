// Text as MDATK's script generators write it (text.hpp).

#include "mdbridge/workflow/text.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <limits>
#include <stdexcept>
#include <string>
#include <system_error>

#include "mdbridge/core/json.hpp"
#include "mdbridge/core/python.hpp"
#include "mdbridge/core/text.hpp"
#include "mdbridge/version.hpp"

namespace mdbridge::workflow::text {

namespace {

// --- the format-spec mini-language ----------------------------------------------------------------

struct Spec {
    char32_t fill = U' ';
    bool fillGiven = false;
    char align = 0;  // '<' '>' '=' '^', 0: the type's default
    char sign = 0;   // '+' '-' ' ', 0: '-'
    bool noNegZero = false;
    bool alternate = false;
    std::int64_t width = -1;
    char grouping = 0;  // ',' '_'
    std::int64_t precision = -1;
    char type = 0;
};

// LUA-12: the largest width and precision of a format spec (Python takes any up to Py_ssize_t, which
// lets one call allocate gigabytes)
constexpr std::int64_t kMaxFormatWidth = 100000;

bool isAlign(char32_t c) {
    return c == U'<' || c == U'>' || c == U'=' || c == U'^';
}

// The digits at `at` as a number (Python: "Too many decimal digits in format string" past
// Py_ssize_t); -1 when there are none.
std::int64_t readNumber(const std::u32string& spec, std::size_t& at) {
    std::int64_t number = -1;
    while (at < spec.size() && spec[at] >= U'0' && spec[at] <= U'9') {
        const std::int64_t digit = static_cast<std::int64_t>(spec[at] - U'0');
        if (number < 0) {
            number = 0;
        }
        if (number > (std::numeric_limits<std::int64_t>::max() - digit) / 10) {
            throw FormatError("Too many decimal digits in format string");
        }
        number = number * 10 + digit;
        ++at;
    }
    return number;
}

// parse_internal_render_format_spec of CPython 3.13 (Python/formatter_unicode.c), as behaviour.
Spec parseSpec(std::string_view text, char defaultAlign, std::string_view typeName) {
    const std::u32string spec = core::decodeUtf8(text);
    Spec s;
    std::size_t at = 0;
    bool alignGiven = false;
    if (spec.size() >= 2 && isAlign(spec[1])) {
        s.fill = spec[0];
        s.fillGiven = true;
        s.align = static_cast<char>(spec[1]);
        alignGiven = true;
        at = 2;
    } else if (!spec.empty() && isAlign(spec[0])) {
        s.align = static_cast<char>(spec[0]);
        alignGiven = true;
        at = 1;
    }
    if (at < spec.size() && (spec[at] == U'+' || spec[at] == U'-' || spec[at] == U' ')) {
        s.sign = static_cast<char>(spec[at]);
        ++at;
    }
    if (at < spec.size() && spec[at] == U'z') {
        s.noNegZero = true;
        ++at;
    }
    if (at < spec.size() && spec[at] == U'#') {
        s.alternate = true;
        ++at;
    }
    if (!s.fillGiven && at < spec.size() && spec[at] == U'0') {
        s.fill = U'0';
        if (!alignGiven && defaultAlign == '>') {
            s.align = '=';
        }
        ++at;
    }
    s.width = readNumber(spec, at);
    if (s.width > kMaxFormatWidth) {  // LUA-12: Python pads to any width; a generator's fields are short
        throw FormatError("the format width " + std::to_string(s.width) + " is larger than " +
                          std::to_string(kMaxFormatWidth) + " (MDBridge's limit)");
    }
    if (at < spec.size() && (spec[at] == U',' || spec[at] == U'_')) {
        s.grouping = static_cast<char>(spec[at]);
        ++at;
        if (at < spec.size() && (spec[at] == U',' || spec[at] == U'_')) {
            throw FormatError("Cannot specify both ',' and '_'.");
        }
    }
    if (at < spec.size() && spec[at] == U'.') {
        ++at;
        s.precision = readNumber(spec, at);
        if (s.precision < 0) {
            throw FormatError("Format specifier missing precision");
        }
        if (s.precision > kMaxFormatWidth) {
            throw FormatError("the format precision " + std::to_string(s.precision) + " is larger than " +
                              std::to_string(kMaxFormatWidth) + " (MDBridge's limit)");
        }
    }
    if (spec.size() - at > 1) {
        throw FormatError("Invalid format specifier '" + std::string(text) + "' for object of type '" +
                          std::string(typeName) + "'");
    }
    if (at < spec.size()) {
        if (spec[at] > 0x7f) {
            throw FormatError("Invalid format specifier '" + std::string(text) + "' for object of type '" +
                              std::string(typeName) + "'");
        }
        s.type = static_cast<char>(spec[at]);
    }
    if (s.align == 0) {
        s.align = defaultAlign;
    }
    if (s.grouping != 0) {
        switch (s.type) {
            case 'd': case 'e': case 'f': case 'g': case 'E': case 'G': case '%': case 'F': case 0:
                break;
            case 'b': case 'o': case 'x': case 'X':
                if (s.grouping == '_') {
                    break;
                }
                [[fallthrough]];
            default:
                throw FormatError(std::string("Cannot specify '") + s.grouping + "' with '" + s.type + "'.");
        }
    }
    return s;
}

std::string unknownCode(char type, std::string_view typeName) {
    return std::string("Unknown format code '") + type + "' for object of type '" + std::string(typeName) + "'";
}

void appendRepeated(std::string& out, char32_t c, std::int64_t count) {
    for (std::int64_t i = 0; i < count; ++i) {
        core::appendUtf8(out, c);
    }
}

// Pads `body` (already holding sign and digits) to the width: '<' '>' '^' around it; '=' after the
// first `signLength` bytes (the sign and prefix).
std::string pad(const std::string& body, std::size_t signLength, const Spec& s) {
    const std::int64_t length = static_cast<std::int64_t>(core::characterCount(body));
    if (s.width <= length) {
        return body;
    }
    const std::int64_t padding = s.width - length;
    std::string out;
    switch (s.align) {
        case '<':
            out = body;
            appendRepeated(out, s.fill, padding);
            break;
        case '^':
            appendRepeated(out, s.fill, padding / 2);
            out += body;
            appendRepeated(out, s.fill, padding - padding / 2);
            break;
        case '=':
            out = body.substr(0, signLength);
            appendRepeated(out, s.fill, padding);
            out += body.substr(signLength);
            break;
        default:  // '>'
            appendRepeated(out, s.fill, padding);
            out += body;
            break;
    }
    return out;
}

// _PyUnicode_InsertThousandsGrouping's arithmetic: `digits` in groups of `group` from the right with
// `separator`, padded with zeros (also grouped) to at least `minWidth` characters.
std::string grouped(std::string_view digits, char separator, int group, std::int64_t minWidth) {
    std::vector<std::string> parts;  // from the right
    std::int64_t remaining = static_cast<std::int64_t>(digits.size());
    std::int64_t width = minWidth;
    const std::int64_t separatorLength = separator != 0 ? 1 : 0;
    for (;;) {
        const std::int64_t length = std::min<std::int64_t>(group, std::max<std::int64_t>(std::max(remaining, width), 1));
        const std::int64_t zeros = std::max<std::int64_t>(0, length - remaining);
        const std::int64_t chars = std::max<std::int64_t>(0, std::min(remaining, length));
        std::string part(static_cast<std::size_t>(zeros), '0');
        part += digits.substr(static_cast<std::size_t>(remaining - chars), static_cast<std::size_t>(chars));
        parts.push_back(std::move(part));
        remaining -= chars;
        width -= length;
        if (remaining <= 0 && width <= 0) {
            break;
        }
        width -= separatorLength;
    }
    std::string out;
    for (auto it = parts.rbegin(); it != parts.rend(); ++it) {
        if (!out.empty() && separator != 0) {
            out += separator;
        }
        out += *it;
    }
    return out;
}

// The sign, (prefix,) digits and rest of a number assembled with the spec's sign, grouping, zero
// padding and alignment.
std::string assembleNumber(bool negative, std::string_view prefix, std::string_view digits, std::string_view rest,
                           const Spec& s, int group, bool groupDigits) {
    std::string sign;
    if (negative) {
        sign = "-";
    } else if (s.sign == '+') {
        sign = "+";
    } else if (s.sign == ' ') {
        sign = " ";
    }
    std::string left = sign + std::string(prefix);
    std::string number;
    const char separator = groupDigits ? s.grouping : 0;
    if (s.fill == U'0' && s.align == '=' && groupDigits) {
        const std::int64_t minWidth = s.width - static_cast<std::int64_t>(left.size() + core::characterCount(rest));
        number = grouped(digits, separator, group, minWidth);
    } else if (separator != 0) {
        number = grouped(digits, separator, group, 0);
    } else {
        number = std::string(digits);
    }
    return pad(left + number + std::string(rest), left.size(), s);
}

std::string toDigits(std::uint64_t magnitude, int base, bool upper) {
    if (magnitude == 0) {
        return "0";
    }
    const char* alphabet = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    std::string out;
    while (magnitude != 0) {
        out += alphabet[magnitude % static_cast<std::uint64_t>(base)];
        magnitude /= static_cast<std::uint64_t>(base);
    }
    std::reverse(out.begin(), out.end());
    return out;
}

std::string formatFloatSpec(double x, Spec s);

std::string formatIntSpec(std::int64_t value, const Spec& s, std::string_view typeName = "int") {
    switch (s.type) {
        case 'e': case 'E': case 'f': case 'F': case 'g': case 'G': case '%':
            return formatFloatSpec(static_cast<double>(value), s);
        case 0: case 'd': case 'n': case 'b': case 'o': case 'x': case 'X': case 'c':
            break;
        default:
            throw FormatError(unknownCode(s.type, typeName));
    }
    if (s.precision >= 0) {
        throw FormatError("Precision not allowed in integer format specifier");
    }
    if (s.noNegZero) {
        throw FormatError("Negative zero coercion (z) not allowed in integer format specifier");
    }
    const bool negative = value < 0;
    const std::uint64_t magnitude = negative ? std::uint64_t{0} - static_cast<std::uint64_t>(value)
                                             : static_cast<std::uint64_t>(value);
    switch (s.type) {
        case 0:
        case 'd':
            return assembleNumber(negative, "", toDigits(magnitude, 10, false), "", s, 3, true);
        case 'n':
            if (s.grouping != 0) {
                throw FormatError(std::string("Cannot specify '") + s.grouping + "' with 'n'.");
            }
            return assembleNumber(negative, "", toDigits(magnitude, 10, false), "", s, 3, false);
        case 'b': case 'o': case 'x': case 'X': {
            const int base = s.type == 'b' ? 2 : s.type == 'o' ? 8 : 16;
            std::string prefix;
            if (s.alternate) {
                prefix = std::string("0") + s.type;
            }
            return assembleNumber(negative, prefix, toDigits(magnitude, base, s.type == 'X'), "", s, 4, true);
        }
        case 'c': {
            if (s.sign != 0) {
                throw FormatError("Sign not allowed with integer format specifier 'c'");
            }
            if (s.alternate) {
                throw FormatError("Alternate form (#) not allowed with integer format specifier 'c'");
            }
            if (value < 0 || value > 0x10ffff) {
                throw FormatError("%c arg not in range(0x110000)");
            }
            std::string character;
            core::appendUtf8(character, static_cast<char32_t>(value));
            return pad(character, 0, s);
        }
        default:
            throw FormatError(unknownCode(s.type, typeName));
    }
}

// std::to_chars in a format with a precision (correctly rounded, as Python's dtoa).
std::string toChars(double x, std::chars_format form, int precision) {
    std::array<char, 1200> buffer{};  // 1e308 in fixed notation with up to ~800 decimals
    std::string out;
    const auto result = std::to_chars(buffer.data(), buffer.data() + buffer.size(), x, form, precision);
    if (result.ec == std::errc()) {
        return std::string(buffer.data(), result.ptr);
    }
    // a precision too large for the buffer: grow
    out.resize(static_cast<std::size_t>(precision) + 400);
    const auto big = std::to_chars(out.data(), out.data() + out.size(), x, form, precision);
    out.resize(static_cast<std::size_t>(big.ptr - out.data()));
    return out;
}

// "m.mmme+XX" -> exponent XX
int exponentOf(const std::string& scientific) {
    const std::size_t e = scientific.find('e');
    return std::stoi(scientific.substr(e + 1));
}

void stripTrailingZeros(std::string& mantissa) {
    if (mantissa.find('.') == std::string::npos) {
        return;
    }
    while (!mantissa.empty() && mantissa.back() == '0') {
        mantissa.pop_back();
    }
    if (!mantissa.empty() && mantissa.back() == '.') {
        mantissa.pop_back();
    }
}

// The digits of |x| (finite, not negative) in one of Python's float formats: 'e', 'f', 'g' with a
// precision, or 'r' (repr). `addDot0`: an integral fixed result gets ".0" (format without a type).
std::string floatDigits(double x, char type, std::int64_t precision64, bool alternate, bool addDot0) {
    if (type == 'r') {
        std::string repr = core::pythonFloatRepr(x);
        const std::size_t e = repr.find('e');
        if (alternate && e != std::string::npos && repr.find('.') == std::string::npos) {
            repr.insert(e, ".");
        }
        return repr;
    }
    if (precision64 > 100000) {
        precision64 = 100000;  // beyond any double's digits; Python pads with zeros the same way
    }
    const int precision = static_cast<int>(precision64);
    std::string out;
    if (type == 'f') {
        out = toChars(x, std::chars_format::fixed, precision);
        if (alternate && precision == 0) {
            out += '.';
        }
        return out;
    }
    if (type == 'e') {
        out = toChars(x, std::chars_format::scientific, precision);
        if (alternate && precision == 0) {
            out.insert(out.find('e'), ".");
        }
        return out;
    }
    // 'g'
    const int p = precision == 0 ? 1 : precision;
    const std::string scientific = toChars(x, std::chars_format::scientific, p - 1);
    const int exponent = x == 0.0 ? 0 : exponentOf(scientific);
    // without a type (addDot0), fixed notation ends one digit earlier (CPython's format_float_short)
    if (exponent >= -4 && exponent < (addDot0 ? p - 1 : p)) {
        out = toChars(x, std::chars_format::fixed, p - 1 - exponent);
        if (alternate) {
            if (out.find('.') == std::string::npos) {
                out += '.';
            }
        } else {
            stripTrailingZeros(out);
        }
        if (addDot0 && out.find('.') == std::string::npos) {
            out += ".0";
        }
        return out;
    }
    const std::size_t e = scientific.find('e');
    std::string mantissa = scientific.substr(0, e);
    if (alternate) {
        if (mantissa.find('.') == std::string::npos) {
            mantissa += '.';
        }
    } else {
        stripTrailingZeros(mantissa);
    }
    return mantissa + scientific.substr(e);
}

std::string formatFloatSpec(double x, Spec s) {
    char type = s.type;
    bool addDot0 = false;
    std::int64_t precision = s.precision;
    if (type == 0) {
        addDot0 = true;
        type = 'r';
        if (precision >= 0) {
            type = 'g';
        }
    } else if (type == 'n') {
        type = 'g';
        if (s.grouping != 0) {
            throw FormatError(std::string("Cannot specify '") + s.grouping + "' with 'n'.");
        }
    }
    switch (type) {
        case 'r': case 'e': case 'E': case 'f': case 'F': case 'g': case 'G': case '%':
            break;
        default:
            throw FormatError(unknownCode(s.type, "float"));
    }
    bool percent = false;
    if (type == '%') {
        type = 'f';
        x *= 100.0;
        percent = true;
    }
    if (precision < 0) {
        precision = 6;
    }
    const bool upper = type == 'E' || type == 'F' || type == 'G';
    const char lower = static_cast<char>(upper ? type - 'A' + 'a' : type);
    bool negative = std::signbit(x) && !std::isnan(x);
    std::string digits;
    if (std::isnan(x)) {
        digits = upper ? "NAN" : "nan";
    } else if (std::isinf(x)) {
        digits = upper ? "INF" : "inf";
    } else {
        digits = floatDigits(std::fabs(x), lower, precision, s.alternate, addDot0);
        if (upper) {
            std::transform(digits.begin(), digits.end(), digits.begin(),
                           [](char c) { return c == 'e' ? 'E' : c; });
        }
        if (negative && s.noNegZero) {  // z: a value that rounds to zero loses its sign
            const bool zero = std::all_of(digits.begin(), digits.end(), [](char c) {
                return c == '0' || c == '.' || c == 'e' || c == 'E' || c == '+' || c == '-';
            });
            if (zero) {
                negative = false;
            }
        }
    }
    if (percent) {
        digits += '%';
    }
    if (!std::isfinite(x)) {  // no grouping; zero padding without separators
        Spec plain = s;
        plain.grouping = 0;
        return assembleNumber(negative, "", digits, "", plain, 3, false);
    }
    // the integer part is grouped; the rest (fraction, exponent, %) follows
    std::size_t integerEnd = 0;
    while (integerEnd < digits.size() && digits[integerEnd] >= '0' && digits[integerEnd] <= '9') {
        ++integerEnd;
    }
    return assembleNumber(negative, "", std::string_view(digits).substr(0, integerEnd),
                          std::string_view(digits).substr(integerEnd), s, 3, true);
}

std::string formatString(const std::string& text, const Spec& s) {
    if (s.type != 0 && s.type != 's') {
        throw FormatError(unknownCode(s.type, "str"));
    }
    if (s.sign != 0) {
        throw FormatError("Sign not allowed in string format specifier");
    }
    if (s.noNegZero) {
        throw FormatError("Negative zero coercion (z) not allowed in string format specifier");
    }
    if (s.alternate) {
        throw FormatError("Alternate form (#) not allowed in string format specifier");
    }
    if (s.align == '=') {
        throw FormatError("'=' alignment not allowed in string format specifier");
    }
    if (s.grouping != 0) {
        throw FormatError(std::string("Cannot specify '") + s.grouping + "' with 's'.");
    }
    std::string body = text;
    if (s.precision >= 0 && static_cast<std::uint64_t>(s.precision) < core::characterCount(text)) {
        body = slice(text, 0, true, s.precision, true);
    }
    return pad(body, 0, s);
}

std::string_view pyTypeName(const core::Value& value) {
    return core::pythonTypeName(value);
}

// ascii(): repr() with every character beyond ASCII escaped
std::string asciiOf(const core::Value& value) {
    const std::u32string text = core::decodeUtf8(core::pythonRepr(value));
    std::string out;
    for (const char32_t c : text) {
        if (c < 0x80) {
            out += static_cast<char>(c);
            continue;
        }
        std::array<char, 16> buffer{};
        if (c <= 0xff) {
            std::snprintf(buffer.data(), buffer.size(), "\\x%02x", static_cast<unsigned>(c));
        } else if (c <= 0xffff) {
            std::snprintf(buffer.data(), buffer.size(), "\\u%04x", static_cast<unsigned>(c));
        } else {
            std::snprintf(buffer.data(), buffer.size(), "\\U%08x", static_cast<unsigned>(c));
        }
        out += buffer.data();
    }
    return out;
}

bool isAlnum(char32_t c) {
    return c != U'_' && core::isPythonWordCharacter(c);
}

}  // namespace

// --- format ------------------------------------------------------------------------------------

std::string format(const core::Value& value, std::string_view spec) {
    switch (value.type()) {
        case core::Value::Type::Bool:
            if (spec.empty()) {
                return *value.get<bool>() ? "True" : "False";
            }
            return formatIntSpec(*value.get<bool>() ? 1 : 0, parseSpec(spec, '>', "bool"), "bool");
        case core::Value::Type::Int:
            return formatIntSpec(*value.get<std::int64_t>(), parseSpec(spec, '>', "int"));
        case core::Value::Type::Float:
            return formatFloatSpec(*value.get<double>(), parseSpec(spec, '>', "float"));
        case core::Value::Type::String:
            if (spec.empty()) {
                return *value.get<std::string>();
            }
            return formatString(*value.get<std::string>(), parseSpec(spec, '<', "str"));
        default:
            if (spec.empty()) {
                return core::pythonStr(value);
            }
            throw FormatError("unsupported format string passed to " + std::string(pyTypeName(value)) +
                              ".__format__");
    }
}

std::string formatField(const core::Value& value, std::string_view field) {
    if (field.empty() || field[0] != '!') {
        return format(value, !field.empty() && field[0] == ':' ? field.substr(1) : field);
    }
    if (field.size() < 2) {
        throw FormatError("end of string while looking for conversion specifier");
    }
    const char conversion = field[1];
    std::string_view rest = field.substr(2);
    if (!rest.empty() && rest[0] != ':') {
        throw FormatError("expected ':' after conversion specifier");
    }
    if (!rest.empty()) {
        rest.remove_prefix(1);
    }
    std::string converted;
    switch (conversion) {
        case 'r':
            converted = core::pythonRepr(value);
            break;
        case 's':
            converted = core::pythonStr(value);
            break;
        case 'a':
            converted = asciiOf(value);
            break;
        default:
            throw FormatError(std::string("Unknown conversion specifier ") + conversion);
    }
    return format(core::Value(converted), rest);
}

std::string str(const core::Value& value) {
    return core::pythonStr(value);
}

std::string repr(const core::Value& value) {
    return core::pythonRepr(value);
}

// --- base.py helpers ------------------------------------------------------------------------------

std::string fortranFloat(double x) {
    if (!std::isfinite(x)) {
        throw FormatError("fortran_float: expected a finite number, got " + core::pythonFloatRepr(x));
    }
    if (x == 0.0) {
        return "0.0";
    }
    if (std::fabs(x) >= 1e-4 && std::fabs(x) < 1e7) {
        std::string text = core::pythonFloatRepr(x);
        if (text.find_first_of("eE") != std::string::npos) {
            text = format(core::Value(x), ".6f");
            while (!text.empty() && text.back() == '0') {
                text.pop_back();
            }
        }
        if (text.find('.') == std::string::npos) {
            text += ".0";
        }
        if (!text.empty() && text.back() == '.') {
            text += "0";
        }
        return text;
    }
    const std::string scientific = format(core::Value(x), ".6e");
    const std::size_t e = scientific.find('e');
    std::string mantissa = scientific.substr(0, e);
    while (!mantissa.empty() && mantissa.back() == '0') {
        mantissa.pop_back();
    }
    if (!mantissa.empty() && mantissa.back() == '.') {
        mantissa += "0";
    }
    return mantissa + "e" + std::to_string(std::stoi(scientific.substr(e + 1)));
}

std::string shellQuote(std::string_view text) {
    const std::u32string codes = core::decodeUtf8(text);
    const bool plain = !codes.empty() && std::all_of(codes.begin(), codes.end(), [](char32_t c) {
        return isAlnum(c) || std::u32string_view(U"@%+=:,./-_").find(c) != std::u32string_view::npos;
    });
    if (plain) {
        return std::string(text);
    }
    std::string out = "'";
    for (const char c : text) {
        if (c == '\'') {
            out += "'\"'\"'";
        } else {
            out += c;
        }
    }
    return out + "'";
}

std::vector<std::string> extraLines(std::string_view text) {
    std::vector<std::string> out;
    for (const std::string& line : core::pythonSplitlines(text)) {
        if (!core::pythonStrip(line).empty()) {
            out.push_back(core::pythonRstrip(line));
        }
    }
    return out;
}

std::vector<std::string> extraFlags(std::string_view text) {
    std::vector<std::string> out;
    for (const std::string& line : core::pythonSplitlines(text)) {
        // re.split(r"(?:^|\s)#", line, maxsplit=1)[0]: the text before a '#' at the start or after
        // white space
        const std::u32string codes = core::decodeUtf8(line);
        std::size_t cut = codes.size();
        for (std::size_t i = 0; i < codes.size(); ++i) {
            if (codes[i] == U'#' && i == 0) {
                cut = 0;
                break;
            }
            if (codes[i] == U'#' && core::isPythonSpace(codes[i - 1])) {
                cut = i - 1;
                break;
            }
        }
        // the cut is at a code point: re-encode the part before it
        const std::string kept = core::pythonStrip(core::encodeUtf8(std::u32string_view(codes).substr(0, cut)));
        if (!kept.empty()) {
            out.push_back(kept);
        }
    }
    return out;
}

std::vector<std::string> envLines(std::string_view condaEnv, std::string_view envSetup, bool separate,
                                  bool condaSeparate) {
    std::vector<std::string> lines;
    const std::string conda = core::pythonStrip(condaEnv);
    if (!conda.empty()) {
        const bool local = separate && !condaSeparate;
        const std::string indent = local ? "  " : "";
        if (local) {  // WG-45: the comment names the program that sets the variable (MDATK 0.1.4.1: "MDATK")
            lines.emplace_back("# conda only when MDBridge runs this script on this computer; a cluster job skips it");
            lines.push_back("if [ -n \"${" + std::string(kLocalVariable) + ":-}\" ]; then");
        }
        lines.push_back(indent + "eval \"$(conda shell.bash hook)\"");
        lines.push_back(indent + "conda activate " + conda);
        if (local) {
            lines.emplace_back("fi");
        }
    }
    for (const std::string& line : core::pythonSplitlines(envSetup)) {
        if (!core::pythonStrip(line).empty()) {
            lines.push_back(core::pythonRstrip(line));
        }
    }
    return lines;
}

std::vector<std::string> scriptHeader(std::string_view title, const HeaderNames& names, std::string_view condaEnv,
                                      std::string_view envSetup, std::string_view script,
                                      std::span<const std::string> notes, bool separate, bool condaSeparate) {
    std::vector<std::string> lines = {
        "#!/bin/bash",
        "# " + std::string(title),
        "# Project " + names.project + ", step " + format(core::Value(names.step), "02d") + " - written by " +
            std::string(kName) + " " + std::string(kVersion) + " on " + names.today + ".",
        "# " + std::string(kName) + " only writes this script; review it, then run it with: bash " + std::string(script)};
    for (const std::string& note : notes) {
        lines.push_back("# " + note);
    }
    lines.insert(lines.end(), {"", "set -eo pipefail", "cd \"$(dirname \"$0\")\"", ""});
    const std::vector<std::string> env = envLines(condaEnv, envSetup, separate, condaSeparate);
    if (!env.empty()) {
        lines.emplace_back("# Environment");
        lines.insert(lines.end(), env.begin(), env.end());
        lines.emplace_back("");
    }
    return lines;
}

std::string requireFile(std::string_view path, std::string_view what) {
    return "[ -s \"" + std::string(path) + "\" ] || { echo \"ERROR: " + std::string(what) + " did not write " +
           std::string(path) + "\" >&2; exit 1; }";
}

std::vector<std::string> mdbridgeLines(std::string_view program) {
    const bool onPath = program == kMdbridgeOnPath;
    const std::string quoted = shellQuote(program);
    // a path of ordinary characters reads as itself inside "${...:-...}"; any other is assigned
    // quoted (bash reads ' as a quote even inside a double-quoted ${...:-...})
    std::string assignment = quoted == program ? "MDBRIDGE=\"${MDBRIDGE:-" + quoted + "}\""
                                        : "[ -n \"${MDBRIDGE:-}\" ] || MDBRIDGE=" + quoted;
    // D3 (WG-30): the version that runs, logged, and a warning when it is not the one that wrote the script
    const std::string version = "mdbridge " + std::string(kVersion);
    return {onPath ? "# MDBridge: the mdbridge program on PATH, unless MDBRIDGE names another"
                   : "# MDBridge: the AppImage that wrote this script, unless MDBRIDGE names another",
            std::move(assignment),
            "MDBRIDGE_VERSION=\"$(\"$MDBRIDGE\" --version)\" || { echo \"ERROR: MDBridge cannot be run ($MDBRIDGE): install "
            "it, or set MDBRIDGE to the program\" >&2; exit 1; }",
            "echo \"$MDBRIDGE_VERSION\"",
            "case \"$MDBRIDGE_VERSION\" in \"" + version + " \"*) ;; *) echo \"WARNING: this script was written by " + version +
                "; $MDBRIDGE is $MDBRIDGE_VERSION\" >&2 ;; esac",
            ""};
}

std::string embed(std::string_view body, std::span<const std::string> constantLines, std::string_view call,
                  std::string_view doc, std::span<const std::string> imports) {
    std::string out = "#!/usr/bin/env python3\n\"\"\"" + core::pythonStrip(doc) + "\n\"\"\"\n\n";
    for (const std::string& line : imports) {
        out += line + "\n";
    }
    // the body's lines: the stored text ends with one "\n"
    if (!body.empty() && body.back() == '\n') {
        body.remove_suffix(1);
    }
    out += std::string(body) + "\n";
    out += "\n\n# --- settings written by " + std::string(kName) + " ---\n";
    for (const std::string& line : constantLines) {
        out += line + "\n";
    }
    out += "\n\nif __name__ == \"__main__\":\n    sys.exit(" + std::string(call) + ")\n";
    return out;
}

// --- code points -------------------------------------------------------------------------------------

std::size_t length(std::string_view text) {
    return core::characterCount(text);
}

std::string slice(std::string_view text, std::int64_t start, bool hasStart, std::int64_t stop, bool hasStop) {
    const std::u32string codes = core::decodeUtf8Surrogateescape(text);
    const auto n = static_cast<std::int64_t>(codes.size());
    const auto clamp = [n](std::int64_t index) {
        if (index < 0) {
            index += n;
        }
        return std::clamp<std::int64_t>(index, 0, n);
    };
    const std::int64_t from = hasStart ? clamp(start) : 0;
    const std::int64_t to = hasStop ? clamp(stop) : n;
    if (to <= from) {
        return {};
    }
    // re-encode; surrogate escapes give back their bytes
    std::string out;
    for (std::int64_t i = from; i < to; ++i) {
        const char32_t c = codes[static_cast<std::size_t>(i)];
        if (c >= 0xdc80 && c <= 0xdcff) {
            out += static_cast<char>(c - 0xdc00);
        } else {
            core::appendUtf8(out, c);
        }
    }
    return out;
}

std::string lstrip(std::string_view text) {
    const std::u32string codes = core::decodeUtf8(text);
    std::size_t at = 0;
    while (at < codes.size() && core::isPythonSpace(codes[at])) {
        ++at;
    }
    // the stripped characters are white space, i.e. valid UTF-8: count their bytes
    return std::string(text.substr(core::encodeUtf8(std::u32string_view(codes).substr(0, at)).size()));
}

std::vector<std::string> split(std::string_view text) {
    const std::u32string codes = core::decodeUtf8(text);
    std::vector<std::string> out;
    std::u32string word;
    for (const char32_t c : codes) {
        if (core::isPythonSpace(c)) {
            if (!word.empty()) {
                out.push_back(core::encodeUtf8(word));
                word.clear();
            }
        } else {
            word += c;
        }
    }
    if (!word.empty()) {
        out.push_back(core::encodeUtf8(word));
    }
    return out;
}

}  // namespace mdbridge::workflow::text
