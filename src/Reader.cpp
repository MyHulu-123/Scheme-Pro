#include "Reader.h"
#include "Exception.h"

#include <charconv>
#include <cstdint>
#include <numeric>

namespace {
    constexpr int end_of_input = std::char_traits<char>::eof();

    bool is_whitespace(int ch)
    {
        return ch == ' ' || (ch >= '\t' && ch <= '\r');
    }
}

namespace Lexer {
    bool validSymbol(const std::string& symbol)
    {
        if (symbol.empty()) return false;
        if (symbol.size() == 1 && CharSets::is_peculiar_identifier(symbol.front())) return true;
        if (!CharSets::is_initial(symbol.front())) return symbol == "...";

        for (auto it = symbol.begin() + 1; it != symbol.end(); ++it) {
            if (!CharSets::is_initial(*it) && !CharSets::is_digit(*it) &&
                !CharSets::is_special_subsequent(*it)) return false;
        }
        return true;
    }

    bool CharSets::is_digit(char ch)
    {
        return '0' <= ch && ch <= '9';
    }

    bool CharSets::is_hex_digit(char ch)
    {
        return is_digit(ch) || ('a' <= ch && ch <= 'f') || ('A' <= ch && ch <= 'F');
    }

    bool CharSets::is_initial(char ch)
    {
        if (('a' <= ch && ch <= 'z') || ('A' <= ch && ch <= 'Z')) return true;

        switch (ch) {
        case '!': case '$': case '%': case '&': case '*': case '/': case ':':
        case '<': case '=': case '>': case '?': case '^': case '_': case '~':
            return true;
        default:
            return false;
        }
    }

    bool CharSets::is_special_subsequent(char ch)
    {
        return ch == '+' || ch == '-' || ch == '.' || ch == '@';
    }

    bool CharSets::is_peculiar_identifier(char ch)
    {
        return ch == '+' || ch == '-';
    }

    bool CharSets::is_delimiter(char ch)
    {
        return is_whitespace(ch) || ch == '(' || ch == ')' || ch == '"' ||
               ch == ';' || ch == '\'';
    }

    bool digit_check(size_t radix, char ch)
    {
        if (CharSets::is_digit(ch)) return static_cast<size_t>(ch - '0') < radix;
        return radix == 16 && CharSets::is_hex_digit(ch);
    }

    std::optional<std::variant<int, std::pair<int, int>>>
    validNumber(const std::string& number)
    {
        const char* first = number.data();
        const char* last = first + number.size();
        int radix = 10;
        if (number.size() >= 2 && *first == '#') {
            switch (first[1]) {
            case 'b': radix = 2; break;
            case 'o': radix = 8; break;
            case 'd': break;
            case 'x': radix = 16; break;
            default: return std::nullopt;
            }
            first += 2;
        }
        if (first != last && *first == '+') {
            ++first;
            if (first == last || !digit_check(radix, *first)) return std::nullopt;
        }

        int numerator;
        const auto result = std::from_chars(first, last, numerator, radix);
        if (result.ec != std::errc{}) return std::nullopt;
        if (result.ptr == last) return numerator;
        if (*result.ptr != '/') return std::nullopt;

        const char* denominator_start = result.ptr + 1;
        if (denominator_start == last || !digit_check(radix, *denominator_start)) {
            return std::nullopt;
        }

        int denominator;
        const auto tail = std::from_chars(denominator_start, last, denominator, radix);
        if (tail.ec != std::errc{} || tail.ptr != last || denominator <= 0) return std::nullopt;

        const int divisor = static_cast<int>(
            std::gcd(static_cast<std::int64_t>(numerator), static_cast<std::int64_t>(denominator)));
        return std::pair{numerator / divisor, denominator / divisor};
    }
}

namespace Reader {
    CharStream::CharStream(std::istream& input) : in_(input) {}

    int CharStream::peek() const
    {
        return in_.peek();
    }

    int CharStream::get()
    {
        const int character = in_.get();
        if (character == '\n') ++line_;
        return character;
    }

    namespace {
        using SchemeException::Invalid_Token;
        using SchemeException::Reading_Error;
        using SchemeException::Unexpected_Token;

        bool ends_token(int ch)
        {
            return ch == end_of_input || Lexer::CharSets::is_delimiter(static_cast<char>(ch));
        }

        int next_significant(CharStream& stream) //跳过空格与注释后有可能作为token的字符或EOF
        {
            int ch = stream.get();
            while (is_whitespace(ch) || ch == ';') {
                if (ch == ';') {
                    do { ch = stream.get(); } while (ch != '\n' && ch != end_of_input);
                    if (ch == end_of_input) break;
                }
                ch = stream.get();
            }
            return ch;
        }

        Datum make_pair_datum(Datum head, Datum tail) //生成Pair
        {
            return Datum(std::make_shared<PairDatum>(std::pair{std::move(head), std::move(tail)}));
        }

        Datum read_started(CharStream& stream, int first); //声明read_started

        Datum read_list(CharStream& stream) //生成list
        {
            const Datum& nil = NilAccessor::nil_datum();
            Datum list = nil;
            Datum* tail = &list;
            for (int first = next_significant(stream); first != ')'; first = next_significant(stream)) {
                if (first == end_of_input) throw Reading_Error("Unterminated list");
                if (first == '.' && ends_token(stream.peek())) {
                    if (tail == &list) throw Unexpected_Token("Dot requires a preceding list element");
                    *tail = read_datum(stream);
                    if (next_significant(stream) != ')') {
                        throw Unexpected_Token("Expected ')' after dotted tail");
                    }
                    break;
                }
                *tail = make_pair_datum(read_started(stream, first), nil);
                tail = &static_cast<PairDatum&>(*tail->base).value.second;
            }
            return list;
        }

        Datum read_string(CharStream& stream)
        {
            std::string value;
            for (int ch = stream.get(); ch != '"'; ch = stream.get()) {
                if (ch == end_of_input) throw Reading_Error("Unterminated string");
                if (ch == '\\') {
                    ch = stream.get();
                    switch (ch) {
                    case 'n': ch = '\n'; break;
                    case 't': ch = '\t'; break; //处理换行和制表符
                    case '\\': case '"': break; //作为普通字符
                    case end_of_input: throw Reading_Error("Unterminated string escape");
                    default: throw Invalid_Token("Invalid string escape");
                    }
                }
                value.push_back(static_cast<char>(ch));
            }
            return Datum(std::make_shared<StringDatum>(std::move(value)));
        }

        Datum read_atom(CharStream& stream, int first)
        {
            if (first == '#' && stream.peek() == '\\') {
                stream.get();
                const int ch = stream.get();
                if (ch == end_of_input) throw Reading_Error("Missing character after #\\");
                const bool delimited = ends_token(stream.peek());
                if (ch > 127 || !delimited) {
                    while (!ends_token(stream.peek())) stream.get();
                    throw Invalid_Token("Invalid character literal");
                }
                return Datum(std::make_shared<CharacterDatum>(static_cast<char>(ch)));
            }

            std::string token(1, static_cast<char>(first));
            while (!ends_token(stream.peek())) token.push_back(static_cast<char>(stream.get()));

            if (token.size() == 2 && first == '#') {
                switch (token[1]) {
                case 't': return Datum(std::make_shared<BooleanDatum>(true));
                case 'f': return Datum(std::make_shared<BooleanDatum>(false));
                }
            }
            if (Lexer::validSymbol(token)) return Datum(std::make_shared<SymbolDatum>(std::move(token)));
            if (const auto number = Lexer::validNumber(token)) {
                if (const auto* integer = std::get_if<int>(&*number)) {
                    return Datum(std::make_shared<IntegerDatum>(*integer));
                }
                return Datum(std::make_shared<RationalNumberDatum>(std::get<std::pair<int, int>>(*number)));
            }
            throw Invalid_Token("Invalid token: " + token);
        }

        Datum read_quote(CharStream& stream)
        {
            Datum argument = read_datum(stream);
            return make_pair_datum(Datum(std::make_shared<SymbolDatum>("quote")),
                                   make_pair_datum(std::move(argument), NilAccessor::nil_datum()));
        }

        Datum read_started(CharStream& stream, int first) //开始读取
        {
            switch (first) {
            case end_of_input:
                throw Reading_Error("No datum before EOF");
            case ')':
                throw Unexpected_Token("Unexpected ')'");
            case '(':
                return read_list(stream);
            case '"':
                return read_string(stream);
            case '\'':
                return read_quote(stream);
            default:
                return read_atom(stream, first);
            }
        }
    }

    Datum read_datum(CharStream& stream)
    {
        return read_started(stream, next_significant(stream));
    }
}
