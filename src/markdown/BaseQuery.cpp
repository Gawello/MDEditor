#include "markdown/BaseQuery.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <map>
#include <optional>
#include <set>

namespace bases {

// --- Values ---

Value Value::fromBool(bool b)
{
    Value v;
    v.type = Type::Bool;
    v.boolean = b;
    return v;
}

Value Value::fromNumber(double n)
{
    Value v;
    v.type = Type::Number;
    v.number = n;
    return v;
}

Value Value::fromString(std::u16string s)
{
    Value v;
    v.type = Type::String;
    v.text = std::move(s);
    return v;
}

Value Value::fromDate(double ms, bool hasTime)
{
    Value v;
    v.type = Type::Date;
    v.number = ms;
    v.hasTime = hasTime;
    return v;
}

Value Value::error(std::u16string message)
{
    Value v;
    v.type = Type::Error;
    v.text = std::move(message);
    return v;
}

namespace {

using U = std::u16string;
using V = std::u16string_view;
using Type = Value::Type;

U ascii(const std::string &s)
{
    return U(s.begin(), s.end());
}

std::string narrow(V s)
{
    std::string out;
    for (char16_t c : s)
        out += c < 0x80 ? char(c) : '?';
    return out;
}

char16_t lower(char16_t c)
{
    return c >= u'A' && c <= u'Z' ? char16_t(c - u'A' + u'a') : c;
}

U lowered(V s)
{
    U out(s);
    for (char16_t &c : out)
        c = lower(c);
    return out;
}

U trim(V s)
{
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == u' ' || s[a] == u'\t' || s[a] == u'\n'))
        ++a;
    while (b > a && (s[b - 1] == u' ' || s[b - 1] == u'\t' || s[b - 1] == u'\n'))
        --b;
    return U(s.substr(a, b - a));
}

const char16_t *typeName(Type t)
{
    switch (t) {
    case Type::Null: return u"Null";
    case Type::Bool: return u"Boolean";
    case Type::Number: return u"Number";
    case Type::String: return u"String";
    case Type::Date: return u"Date";
    case Type::Duration: return u"Duration";
    case Type::List: return u"List";
    case Type::Link: return u"Link";
    case Type::File: return u"File";
    case Type::Object: return u"Object";
    case Type::Error: return u"Error";
    }
    return u"";
}

// JavaScript's Number#toString: integers plainly, otherwise the shortest text that reads back the same.
U numberText(double n)
{
    if (std::isnan(n))
        return u"NaN";
    if (std::isinf(n))
        return n > 0 ? u"Infinity" : u"-Infinity";
    char buffer[64];
    std::to_chars_result result;
    if (n == std::floor(n) && std::abs(n) < 1e21)
        result = std::to_chars(buffer, buffer + sizeof buffer, n, std::chars_format::fixed, 0);
    else
        result = std::to_chars(buffer, buffer + sizeof buffer, n);
    return ascii(std::string(buffer, result.ptr));
}

U fixed(double n, int digits)
{
    char buffer[400];
    const auto result = std::to_chars(buffer, buffer + sizeof buffer, n, std::chars_format::fixed, std::clamp(digits, 0, 100));
    return ascii(std::string(buffer, result.ptr));
}

// --- Dates (proleptic Gregorian, local time, no time zones) ---

long long daysFromCivil(long long y, unsigned m, unsigned d)
{
    y -= m <= 2;
    const long long era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = unsigned(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

struct Civil {
    int year, month, day, hour, minute, second, ms, weekday; // weekday: 0 = Sunday
};

Civil civil(double ms)
{
    long long total = (long long)std::floor(ms);
    long long days = total >= 0 ? total / 86400000 : -((-total + 86399999) / 86400000);
    long long rest = total - days * 86400000;
    const long long z = days + 719468;
    const long long era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = unsigned(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const long long y = (long long)yoe + era * 400;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    const unsigned d = doy - (153 * mp + 2) / 5 + 1;
    const unsigned m = mp < 10 ? mp + 3 : mp - 9;
    Civil c;
    c.year = int(y + (m <= 2));
    c.month = int(m);
    c.day = int(d);
    c.hour = int(rest / 3600000);
    rest %= 3600000;
    c.minute = int(rest / 60000);
    rest %= 60000;
    c.second = int(rest / 1000);
    c.ms = int(rest % 1000);
    c.weekday = int(((days % 7) + 11) % 7); // 1970-01-01 was a Thursday
    return c;
}

U pad(int n, int width)
{
    U s = ascii(std::to_string(std::abs(n)));
    while (int(s.size()) < width)
        s.insert(s.begin(), u'0');
    return n < 0 ? u"-" + s : s;
}

const char16_t *const monthNames[] = {u"January", u"February", u"March",     u"April",   u"May",      u"June",
                                      u"July",    u"August",   u"September", u"October", u"November", u"December"};
const char16_t *const dayNames[] = {u"Sunday", u"Monday", u"Tuesday", u"Wednesday", u"Thursday", u"Friday", u"Saturday"};

// moment.js tokens, the common ones.
U formatDate(double ms, V format)
{
    const Civil c = civil(ms);
    U out;
    size_t i = 0;
    const auto run = [&](char16_t ch) {
        size_t n = 0;
        while (i + n < format.size() && format[i + n] == ch)
            ++n;
        return n;
    };
    while (i < format.size()) {
        const char16_t ch = format[i];
        if (ch == u'[') {
            const size_t close = format.find(u']', i);
            out += format.substr(i + 1, (close == V::npos ? format.size() : close) - i - 1);
            i = close == V::npos ? format.size() : close + 1;
            continue;
        }
        const size_t n = run(ch);
        switch (ch) {
        case u'Y':
            out += n == 2 ? pad(c.year % 100, 2) : pad(c.year, 4);
            break;
        case u'M':
            out += n >= 4 ? U(monthNames[c.month - 1]) : n == 3 ? U(monthNames[c.month - 1]).substr(0, 3) : pad(c.month, n == 2 ? 2 : 1);
            break;
        case u'D':
            out += pad(c.day, n == 2 ? 2 : 1);
            break;
        case u'd':
            out += n >= 4 ? U(dayNames[c.weekday]) : n == 3 ? U(dayNames[c.weekday]).substr(0, 3) : pad(c.weekday, 1);
            break;
        case u'H':
            out += pad(c.hour, n == 2 ? 2 : 1);
            break;
        case u'h':
            out += pad(c.hour % 12 == 0 ? 12 : c.hour % 12, n == 2 ? 2 : 1);
            break;
        case u'm':
            out += pad(c.minute, n == 2 ? 2 : 1);
            break;
        case u's':
            out += pad(c.second, n == 2 ? 2 : 1);
            break;
        case u'S':
            out += pad(c.ms, 3).substr(0, n);
            break;
        case u'A':
            out += c.hour < 12 ? u"AM" : u"PM";
            break;
        case u'a':
            out += c.hour < 12 ? u"am" : u"pm";
            break;
        default:
            out += U(n, ch);
        }
        i += n;
    }
    return out;
}

// A calendar step: months and years keep the day (overflowing like JavaScript's Date), the rest is time.
double addToDate(double ms, double amount, char16_t unit)
{
    if (unit == u'M' || unit == u'y') {
        Civil c = civil(ms);
        const long long months = (long long)c.year * 12 + (c.month - 1) + (long long)amount * (unit == u'y' ? 12 : 1);
        const long long year = months >= 0 ? months / 12 : (months - 11) / 12;
        const int month = int(months - year * 12) + 1;
        return double(daysFromCivil(year, unsigned(month), 1) + (c.day - 1)) * 86400000.0
            + c.hour * 3600000.0 + c.minute * 60000.0 + c.second * 1000.0 + c.ms;
    }
    double unitMs = 0;
    switch (unit) {
    case u'w': unitMs = 7 * 86400000.0; break;
    case u'd': unitMs = 86400000.0; break;
    case u'h': unitMs = 3600000.0; break;
    case u'm': unitMs = 60000.0; break;
    case u's': unitMs = 1000.0; break;
    default: unitMs = 1;
    }
    return ms + amount * unitMs;
}

// "1 day", "2 weeks", "-3h", "1y 2M": the steps it makes, or nothing if it isn't a duration.
std::optional<std::vector<std::pair<double, char16_t>>> parseDuration(V text)
{
    std::vector<std::pair<double, char16_t>> steps;
    size_t i = 0;
    const auto skip = [&] {
        while (i < text.size() && (text[i] == u' ' || text[i] == u','))
            ++i;
    };
    skip();
    if (i == text.size())
        return std::nullopt;
    while (i < text.size()) {
        const size_t start = i;
        if (i < text.size() && (text[i] == u'-' || text[i] == u'+'))
            ++i;
        while (i < text.size() && ((text[i] >= u'0' && text[i] <= u'9') || text[i] == u'.'))
            ++i;
        double amount = 0;
        const std::string digits = narrow(text.substr(start, i - start));
        if (digits.empty() || digits == "-" || digits == "+") {
            amount = digits == "-" ? -1 : 1;
        } else {
            const char *b = digits.data() + (digits[0] == '+' ? 1 : 0);
            if (std::from_chars(b, digits.data() + digits.size(), amount).ec != std::errc())
                return std::nullopt;
        }
        while (i < text.size() && text[i] == u' ')
            ++i;
        const size_t unitStart = i;
        while (i < text.size() && ((text[i] >= u'a' && text[i] <= u'z') || (text[i] >= u'A' && text[i] <= u'Z')))
            ++i;
        const U unit(text.substr(unitStart, i - unitStart));
        const U low = lowered(unit);
        char16_t code = 0;
        if (unit == u"M" || low == u"month" || low == u"months" || low == u"mo")
            code = u'M';
        else if (low == u"y" || low == u"year" || low == u"years" || low == u"yr" || low == u"yrs")
            code = u'y';
        else if (low == u"w" || low == u"week" || low == u"weeks")
            code = u'w';
        else if (low == u"d" || low == u"day" || low == u"days")
            code = u'd';
        else if (low == u"h" || low == u"hour" || low == u"hours" || low == u"hr" || low == u"hrs")
            code = u'h';
        else if (unit == u"m" || low == u"minute" || low == u"minutes" || low == u"min" || low == u"mins")
            code = u'm';
        else if (low == u"s" || low == u"second" || low == u"seconds" || low == u"sec" || low == u"secs")
            code = u's';
        else if (low == u"ms" || low == u"millisecond" || low == u"milliseconds")
            code = u'S';
        else
            return std::nullopt;
        steps.emplace_back(amount, code);
        skip();
    }
    return steps;
}

double durationMs(const std::vector<std::pair<double, char16_t>> &steps)
{
    double ms = 0;
    for (const auto &[amount, unit] : steps) {
        switch (unit) {
        case u'y': ms += amount * 365.25 * 86400000.0; break;
        case u'M': ms += amount * 30.4375 * 86400000.0; break;
        default: ms = addToDate(ms, amount, unit);
        }
    }
    return ms;
}

U durationText(double ms)
{
    const double abs = std::abs(ms);
    struct Unit {
        double ms;
        const char16_t *one, *many;
    };
    // Like Obsidian: no weeks ("9 days"), a year from 365 days on.
    static const Unit units[] = {{365 * 86400000.0, u"year", u"years"},   {30 * 86400000.0, u"month", u"months"},
                                 {86400000.0, u"day", u"days"},
                                 {3600000.0, u"hour", u"hours"},           {60000.0, u"minute", u"minutes"},
                                 {1000.0, u"second", u"seconds"}};
    for (const Unit &u : units) {
        if (abs >= u.ms) {
            const double n = std::floor(abs / u.ms);
            return (ms < 0 ? U(u"-") : U()) + numberText(n) + u' ' + (n == 1 ? u.one : u.many);
        }
    }
    return numberText(ms) + u" milliseconds";
}

U relativeText(double ms, double now)
{
    const double diff = now - ms;
    const double abs = std::abs(diff);
    U amount;
    if (abs < 45000)
        amount = u"a few seconds";
    else if (abs < 90000)
        amount = u"a minute";
    else if (abs < 45 * 60000.0)
        amount = numberText(std::round(abs / 60000)) + u" minutes";
    else if (abs < 90 * 60000.0)
        amount = u"an hour";
    else if (abs < 22 * 3600000.0)
        amount = numberText(std::round(abs / 3600000)) + u" hours";
    else if (abs < 36 * 3600000.0)
        amount = u"a day";
    else if (abs < 26 * 86400000.0)
        amount = numberText(std::round(abs / 86400000)) + u" days";
    else if (abs < 45 * 86400000.0)
        amount = u"a month";
    else if (abs < 320 * 86400000.0)
        amount = numberText(std::round(abs / (30.4375 * 86400000))) + u" months";
    else if (abs < 548 * 86400000.0)
        amount = u"a year";
    else
        amount = numberText(std::round(abs / (365.25 * 86400000))) + u" years";
    return diff >= 0 ? amount + u" ago" : u"in " + amount;
}

// --- Expressions ---

struct Node {
    enum class Kind { Number, String, Bool, Null, Ident, Member, Index, Call, Unary, Binary, ListLiteral };
    Kind kind = Kind::Null;
    double number = 0;
    bool boolean = false;
    U text; // literal text, identifier, member name, operator
    std::vector<Node> children; // Member: object; Index: object, index; Call: callee, args...; Unary/Binary: operands
};

struct Token {
    enum class Kind { Number, String, Ident, Op, End };
    Kind kind = Kind::End;
    U text;
    double number = 0;
};

class Parser {
public:
    explicit Parser(V text)
        : m_text(text)
    {
        advance();
    }

    std::optional<Node> parse(U *error)
    {
        Node node = expression();
        if (m_error.empty() && m_token.kind != Token::Kind::End)
            m_error = u"Unexpected \"" + m_token.text + u"\"";
        if (!m_error.empty()) {
            if (error)
                *error = m_error;
            return std::nullopt;
        }
        return node;
    }

private:
    void advance()
    {
        while (m_at < m_text.size() && (m_text[m_at] == u' ' || m_text[m_at] == u'\t' || m_text[m_at] == u'\n'))
            ++m_at;
        m_token = Token();
        if (m_at >= m_text.size())
            return;
        const char16_t c = m_text[m_at];
        if ((c >= u'0' && c <= u'9') || (c == u'.' && m_at + 1 < m_text.size() && m_text[m_at + 1] >= u'0' && m_text[m_at + 1] <= u'9')) {
            const size_t start = m_at;
            while (m_at < m_text.size() && ((m_text[m_at] >= u'0' && m_text[m_at] <= u'9') || m_text[m_at] == u'.'))
                ++m_at;
            const std::string digits = narrow(m_text.substr(start, m_at - start));
            m_token.kind = Token::Kind::Number;
            std::from_chars(digits.data(), digits.data() + digits.size(), m_token.number);
            m_token.text = U(m_text.substr(start, m_at - start));
            return;
        }
        if (c == u'"' || c == u'\'') {
            ++m_at;
            U s;
            while (m_at < m_text.size() && m_text[m_at] != c) {
                if (m_text[m_at] == u'\\' && m_at + 1 < m_text.size()) {
                    ++m_at;
                    const char16_t e = m_text[m_at];
                    s += e == u'n' ? u'\n' : e == u't' ? u'\t' : e;
                } else {
                    s += m_text[m_at];
                }
                ++m_at;
            }
            if (m_at >= m_text.size())
                m_error = u"Unterminated string";
            ++m_at;
            m_token.kind = Token::Kind::String;
            m_token.text = s;
            return;
        }
        if ((c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') || c == u'_' || c == u'$' || c > 0x7f) {
            const size_t start = m_at;
            while (m_at < m_text.size()
                   && ((m_text[m_at] >= u'a' && m_text[m_at] <= u'z') || (m_text[m_at] >= u'A' && m_text[m_at] <= u'Z')
                       || (m_text[m_at] >= u'0' && m_text[m_at] <= u'9') || m_text[m_at] == u'_' || m_text[m_at] == u'$'
                       || m_text[m_at] > 0x7f))
                ++m_at;
            m_token.kind = Token::Kind::Ident;
            m_token.text = U(m_text.substr(start, m_at - start));
            return;
        }
        static const V two[] = {u"==", u"!=", u"<=", u">=", u"&&", u"||"};
        for (V op : two) {
            if (m_text.substr(m_at, 2) == op) {
                m_token.kind = Token::Kind::Op;
                m_token.text = U(op);
                m_at += 2;
                return;
            }
        }
        m_token.kind = Token::Kind::Op;
        m_token.text = U(1, c);
        ++m_at;
    }

    bool isOp(V op) const { return m_token.kind == Token::Kind::Op && m_token.text == op; }

    void expect(V op)
    {
        if (!isOp(op)) {
            if (m_error.empty())
                m_error = u"Expected \"" + U(op) + u"\"";
            return;
        }
        advance();
    }

    Node binary(Node left, U op, Node right)
    {
        Node n;
        n.kind = Node::Kind::Binary;
        n.text = std::move(op);
        n.children.push_back(std::move(left));
        n.children.push_back(std::move(right));
        return n;
    }

    Node expression() { return orExpr(); }

    Node orExpr()
    {
        Node left = andExpr();
        while (m_error.empty() && isOp(u"||")) {
            advance();
            left = binary(std::move(left), u"||", andExpr());
        }
        return left;
    }

    Node andExpr()
    {
        Node left = equality();
        while (m_error.empty() && isOp(u"&&")) {
            advance();
            left = binary(std::move(left), u"&&", equality());
        }
        return left;
    }

    Node equality()
    {
        Node left = relational();
        while (m_error.empty() && (isOp(u"==") || isOp(u"!="))) {
            const U op = m_token.text;
            advance();
            left = binary(std::move(left), op, relational());
        }
        return left;
    }

    Node relational()
    {
        Node left = additive();
        while (m_error.empty() && (isOp(u"<") || isOp(u">") || isOp(u"<=") || isOp(u">="))) {
            const U op = m_token.text;
            advance();
            left = binary(std::move(left), op, additive());
        }
        return left;
    }

    Node additive()
    {
        Node left = multiplicative();
        while (m_error.empty() && (isOp(u"+") || isOp(u"-"))) {
            const U op = m_token.text;
            advance();
            left = binary(std::move(left), op, multiplicative());
        }
        return left;
    }

    Node multiplicative()
    {
        Node left = unary();
        while (m_error.empty() && (isOp(u"*") || isOp(u"/") || isOp(u"%"))) {
            const U op = m_token.text;
            advance();
            left = binary(std::move(left), op, unary());
        }
        return left;
    }

    Node unary()
    {
        if (isOp(u"!") || isOp(u"-")) {
            Node n;
            n.kind = Node::Kind::Unary;
            n.text = m_token.text;
            advance();
            n.children.push_back(unary());
            return n;
        }
        return postfix();
    }

    Node postfix()
    {
        Node node = primary();
        while (m_error.empty()) {
            if (isOp(u".")) {
                advance();
                if (m_token.kind != Token::Kind::Ident) {
                    m_error = u"Expected a name after \".\"";
                    break;
                }
                Node member;
                member.kind = Node::Kind::Member;
                member.text = m_token.text;
                member.children.push_back(std::move(node));
                node = std::move(member);
                advance();
            } else if (isOp(u"[")) {
                advance();
                Node index;
                index.kind = Node::Kind::Index;
                index.children.push_back(std::move(node));
                index.children.push_back(expression());
                expect(u"]");
                node = std::move(index);
            } else if (isOp(u"(")) {
                advance();
                Node call;
                call.kind = Node::Kind::Call;
                call.children.push_back(std::move(node));
                while (m_error.empty() && !isOp(u")") && m_token.kind != Token::Kind::End) {
                    call.children.push_back(expression());
                    if (isOp(u","))
                        advance();
                    else
                        break;
                }
                expect(u")");
                node = std::move(call);
            } else {
                break;
            }
        }
        return node;
    }

    Node primary()
    {
        Node n;
        switch (m_token.kind) {
        case Token::Kind::Number:
            n.kind = Node::Kind::Number;
            n.number = m_token.number;
            advance();
            return n;
        case Token::Kind::String:
            n.kind = Node::Kind::String;
            n.text = m_token.text;
            advance();
            return n;
        case Token::Kind::Ident:
            if (m_token.text == u"true" || m_token.text == u"false") {
                n.kind = Node::Kind::Bool;
                n.boolean = m_token.text == u"true";
            } else if (m_token.text == u"null") {
                n.kind = Node::Kind::Null;
            } else {
                n.kind = Node::Kind::Ident;
                n.text = m_token.text;
            }
            advance();
            return n;
        case Token::Kind::Op:
            if (isOp(u"(")) {
                advance();
                n = expression();
                expect(u")");
                return n;
            }
            if (isOp(u"[")) {
                advance();
                n.kind = Node::Kind::ListLiteral;
                while (m_error.empty() && !isOp(u"]") && m_token.kind != Token::Kind::End) {
                    n.children.push_back(expression());
                    if (isOp(u","))
                        advance();
                    else
                        break;
                }
                expect(u"]");
                return n;
            }
            m_error = u"Unexpected \"" + m_token.text + u"\"";
            return n;
        case Token::Kind::End:
            m_error = u"Unexpected end of the formula";
            return n;
        }
        return n;
    }

    V m_text;
    size_t m_at = 0;
    Token m_token;
    U m_error;
};

// --- Evaluation ---

bool truthy(const Value &v)
{
    switch (v.type) {
    case Type::Null:
    case Type::Error:
        return false;
    case Type::Bool:
        return v.boolean;
    case Type::Number:
    case Type::Duration:
        return v.number != 0 && !std::isnan(v.number);
    case Type::String:
        return !v.text.empty();
    case Type::List:
        return !v.list.empty();
    case Type::Object:
        return !v.object.empty();
    default:
        return true;
    }
}

bool isEmptyValue(const Value &v)
{
    switch (v.type) {
    case Type::Null:
        return true;
    case Type::String:
        return v.text.empty();
    case Type::List:
        return v.list.empty();
    case Type::Object:
        return v.object.empty();
    default:
        return false;
    }
}

std::optional<double> asNumber(const Value &v)
{
    if (v.type == Type::Number)
        return v.number;
    if (v.type == Type::String) {
        const std::string digits = narrow(trim(v.text));
        double n = 0;
        if (!digits.empty()) {
            const char *b = digits.data() + (digits[0] == '+' ? 1 : 0);
            const auto [end, ec] = std::from_chars(b, digits.data() + digits.size(), n);
            if (ec == std::errc() && end == digits.data() + digits.size())
                return n;
        }
    }
    return std::nullopt;
}

class Evaluator {
public:
    Evaluator(const Context &context, const json::Value &base, int thisFile = -1)
        : m_context(context)
        , m_base(base)
        , m_this(thisFile >= 0 ? thisFile : context.thisFile)
    {
    }

    Value run(V text, int file)
    {
        const auto parsed = parsedFor(text);
        if (!parsed.node)
            return Value::error(parsed.error);
        m_file = file;
        return eval(*parsed.node);
    }

    Value formula(V name, int file)
    {
        const json::Value *formulas = m_base.find(u"formulas");
        const json::Value *f = formulas ? formulas->find(name) : nullptr;
        if (!f)
            return Value::null();
        const U key = U(name) + u'#' + ascii(std::to_string(file));
        if (const auto cached = m_formulaCache.find(key); cached != m_formulaCache.end())
            return cached->second;
        if (m_active.count(U(name)))
            return Value::error(u"Circular reference in formula \"" + U(name) + u"\"");
        m_active.insert(U(name));
        const int saved = m_file;
        const auto savedLocals = m_locals;
        m_locals.clear();
        const Value result = f->type == json::Value::Type::String ? run(f->string, file)
                             : f->type == json::Value::Type::Number ? Value::fromNumber(f->number)
                                                                    : Value::null();
        m_locals = savedLocals;
        m_file = saved;
        m_active.erase(U(name));
        m_formulaCache.emplace(key, result);
        return result;
    }

    Value property(int file, V id)
    {
        const U normalized = normalizedId(id);
        if (normalized.rfind(u"file.", 0) == 0) {
            Value f;
            f.type = Type::File;
            f.file = file;
            return member(f, V(normalized).substr(5));
        }
        if (normalized.rfind(u"formula.", 0) == 0)
            return formula(V(normalized).substr(8), file);
        return noteProperty(file, V(normalized).substr(5));
    }

private:
    struct Parsed {
        std::shared_ptr<Node> node;
        U error;
    };

    Parsed parsedFor(V text)
    {
        const U key(text);
        if (const auto found = m_parsed.find(key); found != m_parsed.end())
            return found->second;
        Parsed p;
        U error;
        if (auto node = Parser(text).parse(&error))
            p.node = std::make_shared<Node>(std::move(*node));
        else
            p.error = error;
        m_parsed.emplace(key, p);
        return p;
    }

    const File *fileAt(int index) const
    {
        return index >= 0 && size_t(index) < m_context.files.size() ? &m_context.files[size_t(index)] : nullptr;
    }

    Value noteProperty(int file, V key)
    {
        const File *f = fileAt(file);
        if (!f)
            return Value::null();
        for (const auto &[k, v] : f->properties) {
            if (k == key)
                return v;
        }
        // Obsidian's property names are case-insensitive.
        const U low = lowered(key);
        for (const auto &[k, v] : f->properties) {
            if (lowered(k) == low)
                return v;
        }
        return Value::null();
    }

    Value fileValue(int index)
    {
        Value v;
        v.type = Type::File;
        v.file = index;
        return v;
    }

    Value linkTo(int index, U text)
    {
        Value v;
        v.type = Type::Link;
        v.file = index;
        v.text = std::move(text);
        return v;
    }

    Value list(std::vector<Value> items)
    {
        Value v;
        v.type = Type::List;
        v.list = std::move(items);
        return v;
    }

    // The file a value names: a file, a link, a path or a name.
    int fileOf(const Value &v)
    {
        if (v.type == Type::File || v.type == Type::Link)
            return v.file;
        if (v.type == Type::String && m_context.resolve)
            return m_context.resolve(v.text, m_file);
        return -1;
    }

    Value eval(const Node &n)
    {
        switch (n.kind) {
        case Node::Kind::Number:
            return Value::fromNumber(n.number);
        case Node::Kind::String:
            return Value::fromString(n.text);
        case Node::Kind::Bool:
            return Value::fromBool(n.boolean);
        case Node::Kind::Null:
            return Value::null();
        case Node::Kind::ListLiteral: {
            std::vector<Value> items;
            for (const Node &c : n.children)
                items.push_back(eval(c));
            return list(std::move(items));
        }
        case Node::Kind::Ident:
            return identifier(n.text);
        case Node::Kind::Member: {
            const Node &object = n.children[0];
            if (object.kind == Node::Kind::Ident && !m_locals.count(object.text)) {
                if (object.text == u"note")
                    return noteProperty(m_file, n.text);
                if (object.text == u"formula")
                    return formula(n.text, m_file);
            }
            const Value target = eval(object);
            if (target.isError())
                return target;
            return member(target, n.text);
        }
        case Node::Kind::Index: {
            const Node &object = n.children[0];
            const Value index = eval(n.children[1]);
            if (object.kind == Node::Kind::Ident && object.text == u"note" && index.type == Type::String)
                return noteProperty(m_file, index.text);
            if (object.kind == Node::Kind::Ident && object.text == u"formula" && index.type == Type::String)
                return formula(index.text, m_file);
            const Value target = eval(object);
            if (target.isError())
                return target;
            if (index.isError())
                return index;
            if (target.type == Type::List && index.type == Type::Number) {
                long long i = (long long)index.number;
                if (i < 0)
                    i += (long long)target.list.size();
                return i >= 0 && size_t(i) < target.list.size() ? target.list[size_t(i)] : Value::null();
            }
            if (target.type == Type::String && index.type == Type::Number) {
                const long long i = (long long)index.number;
                return i >= 0 && size_t(i) < target.text.size() ? Value::fromString(U(1, target.text[size_t(i)])) : Value::null();
            }
            if (index.type == Type::String)
                return member(target, index.text);
            return Value::null();
        }
        case Node::Kind::Call:
            return call(n);
        case Node::Kind::Unary: {
            const Value x = eval(n.children[0]);
            if (x.isError())
                return x;
            if (n.text == u"!")
                return Value::fromBool(!truthy(x));
            if (x.type == Type::Number)
                return Value::fromNumber(-x.number);
            if (x.type == Type::Duration) {
                Value d = x;
                d.number = -d.number;
                return d;
            }
            return Value::error(u"Invalid operator on " + U(typeName(x.type)));
        }
        case Node::Kind::Binary:
            return binary(n);
        }
        return Value::null();
    }

    Value identifier(const U &name)
    {
        if (const auto local = m_locals.find(name); local != m_locals.end())
            return local->second;
        if (name == u"file")
            return fileValue(m_file);
        if (name == u"this")
            return fileValue(m_this);
        if (name == u"note") {
            Value v;
            v.type = Type::Object;
            if (const File *f = fileAt(m_file))
                v.object = f->properties;
            return v;
        }
        return noteProperty(m_file, name);
    }

    Value compareValues(const U &op, const Value &a, const Value &b)
    {
        int order = 0;
        bool comparable = true;
        const auto parseAsDate = [](const Value &v, double *ms) {
            bool hasTime = false;
            if (v.type == Type::Date) {
                *ms = v.number;
                return true;
            }
            return v.type == Type::String && parseDate(v.text, ms, &hasTime);
        };
        double da = 0, db = 0;
        if ((a.type == Type::Date || b.type == Type::Date) && parseAsDate(a, &da) && parseAsDate(b, &db)) {
            order = da < db ? -1 : da > db ? 1 : 0;
        } else if (auto na = asNumber(a), nb = asNumber(b);
                   na && nb && (a.type == Type::Number || b.type == Type::Number)) {
            order = *na < *nb ? -1 : *na > *nb ? 1 : 0;
        } else if (a.type == Type::Duration && b.type == Type::Duration) {
            order = a.number < b.number ? -1 : a.number > b.number ? 1 : 0;
        } else if (a.type == Type::String && b.type == Type::String) {
            order = a.text < b.text ? -1 : a.text > b.text ? 1 : 0;
        } else if (a.type == Type::Bool && b.type == Type::Bool) {
            order = int(a.boolean) - int(b.boolean);
        } else {
            comparable = false;
        }
        if (op == u"==" || op == u"!=") {
            bool equal = comparable ? order == 0 : equals(a, b);
            return Value::fromBool(op == u"==" ? equal : !equal);
        }
        if (!comparable)
            return Value::fromBool(false);
        if (op == u"<")
            return Value::fromBool(order < 0);
        if (op == u">")
            return Value::fromBool(order > 0);
        if (op == u"<=")
            return Value::fromBool(order <= 0);
        return Value::fromBool(order >= 0);
    }

    bool equals(const Value &a, const Value &b)
    {
        if (a.type == Type::Null || b.type == Type::Null)
            return a.type == b.type;
        if ((a.type == Type::Link || a.type == Type::File) || (b.type == Type::Link || b.type == Type::File)) {
            const int fa = fileOf(a), fb = fileOf(b);
            if (fa >= 0 || fb >= 0)
                return fa == fb;
            return a.text == b.text;
        }
        if (a.type == Type::Bool || b.type == Type::Bool) {
            const auto asText = [](const Value &v) { return v.type == Type::Bool ? U(v.boolean ? u"true" : u"false") : v.text; };
            return asText(a) == asText(b);
        }
        if (a.type == Type::List && b.type == Type::List) {
            if (a.list.size() != b.list.size())
                return false;
            for (size_t i = 0; i < a.list.size(); ++i) {
                if (!truthy(compareValues(u"==", a.list[i], b.list[i])))
                    return false;
            }
            return true;
        }
        return a.type == b.type && a.text == b.text && a.number == b.number;
    }

    Value binary(const Node &n)
    {
        const U &op = n.text;
        if (op == u"&&") {
            const Value a = eval(n.children[0]);
            if (a.isError())
                return a;
            if (!truthy(a))
                return Value::fromBool(false);
            const Value b = eval(n.children[1]);
            return b.isError() ? b : Value::fromBool(truthy(b));
        }
        if (op == u"||") {
            const Value a = eval(n.children[0]);
            if (a.isError())
                return a;
            if (truthy(a))
                return Value::fromBool(true);
            const Value b = eval(n.children[1]);
            return b.isError() ? b : Value::fromBool(truthy(b));
        }
        const Value a = eval(n.children[0]);
        if (a.isError())
            return a;
        const Value b = eval(n.children[1]);
        if (b.isError())
            return b;
        if (op == u"==" || op == u"!=" || op == u"<" || op == u">" || op == u"<=" || op == u">=")
            return compareValues(op, a, b);
        const auto invalid = [&] {
            return Value::error(u"Invalid operator between " + U(typeName(a.type)) + u" and " + U(typeName(b.type)));
        };
        if (op == u"+") {
            if (a.type == Type::Number && b.type == Type::Number)
                return Value::fromNumber(a.number + b.number);
            if (a.type == Type::Date && (b.type == Type::String || b.type == Type::Duration))
                return shiftDate(a, b, 1);
            if (b.type == Type::Date && a.type == Type::Duration)
                return shiftDate(b, a, 1);
            if (a.type == Type::Duration && b.type == Type::Duration) {
                Value d = a;
                d.number += b.number;
                return d;
            }
            if (a.type == Type::List && b.type == Type::List) {
                Value l = a;
                l.list.insert(l.list.end(), b.list.begin(), b.list.end());
                return l;
            }
            if (a.type == Type::String || b.type == Type::String)
                return Value::fromString(display(a, m_context) + display(b, m_context));
            if (a.type == Type::Null || b.type == Type::Null)
                return Value::null();
            return invalid();
        }
        if (op == u"-") {
            if (a.type == Type::Number && b.type == Type::Number)
                return Value::fromNumber(a.number - b.number);
            if (a.type == Type::Date && b.type == Type::Date) {
                Value d;
                d.type = Type::Duration;
                d.number = a.number - b.number;
                return d;
            }
            if (a.type == Type::Date && (b.type == Type::String || b.type == Type::Duration))
                return shiftDate(a, b, -1);
            if (a.type == Type::Duration && b.type == Type::Duration) {
                Value d = a;
                d.number -= b.number;
                return d;
            }
            if (a.type == Type::Null || b.type == Type::Null)
                return Value::null();
            return invalid();
        }
        if (op == u"*" || op == u"/" || op == u"%") {
            if (a.type == Type::Number && b.type == Type::Number) {
                if (op == u"*")
                    return Value::fromNumber(a.number * b.number);
                if (op == u"/")
                    return Value::fromNumber(a.number / b.number);
                return Value::fromNumber(std::fmod(a.number, b.number));
            }
            if (a.type == Type::Duration && b.type == Type::Number && op != u"%") {
                Value d = a;
                d.number = op == u"*" ? a.number * b.number : a.number / b.number;
                return d;
            }
            if (a.type == Type::Null || b.type == Type::Null)
                return Value::null();
            return invalid();
        }
        return invalid();
    }

    Value shiftDate(const Value &date, const Value &by, int sign)
    {
        if (by.type == Type::Duration)
            return Value::fromDate(date.number + sign * by.number, date.hasTime);
        const auto steps = parseDuration(by.text);
        if (!steps)
            return Value::error(u"Invalid duration \"" + by.text + u"\"");
        double ms = date.number;
        for (const auto &[amount, unit] : *steps)
            ms = addToDate(ms, sign * amount, unit);
        const bool time = date.hasTime
            || std::any_of(steps->begin(), steps->end(), [](const auto &s) { return s.second == u'h' || s.second == u'm' || s.second == u's' || s.second == u'S'; });
        return Value::fromDate(ms, time);
    }

    Value member(const Value &target, V name)
    {
        switch (target.type) {
        case Type::File: {
            const File *f = fileAt(target.file);
            if (!f)
                return Value::null();
            if (name == u"name")
                return Value::fromString(f->name);
            if (name == u"basename")
                return Value::fromString(f->basename);
            if (name == u"path")
                return Value::fromString(f->path);
            if (name == u"folder")
                return Value::fromString(f->folder);
            if (name == u"ext")
                return Value::fromString(f->ext);
            if (name == u"size")
                return Value::fromNumber(f->size);
            if (name == u"ctime")
                return Value::fromDate(f->ctime, true);
            if (name == u"mtime")
                return Value::fromDate(f->mtime, true);
            if (name == u"tags") {
                std::vector<Value> tags;
                for (const U &t : f->tags)
                    tags.push_back(Value::fromString(t));
                return list(std::move(tags));
            }
            if (name == u"links" || name == u"embeds") {
                std::vector<Value> links;
                for (size_t i = 0; i < f->links.size(); ++i)
                    links.push_back(linkTo(i < f->linkTargets.size() ? f->linkTargets[i] : -1, f->links[i]));
                return list(std::move(links));
            }
            if (name == u"backlinks") {
                std::vector<Value> links;
                if (size_t(target.file) < m_context.backlinks.size()) {
                    for (int from : m_context.backlinks[size_t(target.file)])
                        links.push_back(linkTo(from, m_context.files[size_t(from)].basename));
                }
                return list(std::move(links));
            }
            if (name == u"properties") {
                Value v;
                v.type = Type::Object;
                v.object = f->properties;
                return v;
            }
            if (name == u"file")
                return target;
            return Value::null();
        }
        case Type::Date: {
            const Civil c = civil(target.number);
            if (name == u"year")
                return Value::fromNumber(c.year);
            if (name == u"month")
                return Value::fromNumber(c.month);
            if (name == u"day")
                return Value::fromNumber(c.day);
            if (name == u"hour")
                return Value::fromNumber(c.hour);
            if (name == u"minute")
                return Value::fromNumber(c.minute);
            if (name == u"second")
                return Value::fromNumber(c.second);
            if (name == u"millisecond")
                return Value::fromNumber(c.ms);
            return Value::null();
        }
        case Type::String:
            if (name == u"length")
                return Value::fromNumber(double(target.text.size()));
            return Value::null();
        case Type::List:
            if (name == u"length")
                return Value::fromNumber(double(target.list.size()));
            return Value::null();
        case Type::Object:
            for (const auto &[k, v] : target.object) {
                if (k == name)
                    return v;
            }
            return Value::null();
        case Type::Link:
            if (target.file >= 0)
                return member(fileValue(target.file), name);
            return Value::null();
        default:
            return Value::null();
        }
    }

    std::vector<Value> args(const Node &call, size_t from = 1)
    {
        std::vector<Value> out;
        for (size_t i = from; i < call.children.size(); ++i)
            out.push_back(eval(call.children[i]));
        return out;
    }

    Value call(const Node &n)
    {
        const Node &callee = n.children[0];
        if (callee.kind == Node::Kind::Ident)
            return function(callee.text, n);
        if (callee.kind != Node::Kind::Member)
            return Value::error(u"Not a function");
        const Value target = eval(callee.children[0]);
        if (target.isError())
            return target;
        return method(target, callee.text, n);
    }

    Value function(const U &name, const Node &n)
    {
        if (name == u"if") {
            if (n.children.size() < 3)
                return Value::error(u"if() needs a condition and a value");
            const Value condition = eval(n.children[1]);
            if (condition.isError())
                return condition;
            if (truthy(condition))
                return eval(n.children[2]);
            return n.children.size() > 3 ? eval(n.children[3]) : Value::null();
        }
        std::vector<Value> a = args(n);
        for (const Value &v : a) {
            if (v.isError())
                return v;
        }
        if (name == u"now")
            return Value::fromDate(m_context.now, true);
        if (name == u"today")
            return Value::fromDate(std::floor(m_context.now / 86400000) * 86400000, false);
        if (name == u"date") {
            if (a.empty())
                return Value::null();
            if (a[0].type == Type::Date)
                return a[0];
            double ms = 0;
            bool hasTime = false;
            if (a[0].type == Type::String && parseDate(a[0].text, &ms, &hasTime))
                return Value::fromDate(ms, hasTime);
            return Value::error(u"Invalid date \"" + display(a[0], m_context) + u"\"");
        }
        if (name == u"duration") {
            if (a.empty() || a[0].type != Type::String)
                return Value::null();
            const auto steps = parseDuration(a[0].text);
            if (!steps)
                return Value::error(u"Invalid duration \"" + a[0].text + u"\"");
            Value d;
            d.type = Type::Duration;
            d.number = durationMs(*steps);
            return d;
        }
        if (name == u"number") {
            if (a.empty())
                return Value::null();
            if (a[0].type == Type::Bool)
                return Value::fromNumber(a[0].boolean ? 1 : 0);
            if (a[0].type == Type::Date || a[0].type == Type::Duration)
                return Value::fromNumber(a[0].number);
            if (const auto number = asNumber(a[0]))
                return Value::fromNumber(*number);
            return Value::error(u"Cannot convert \"" + display(a[0], m_context) + u"\" to a number");
        }
        if (name == u"list") {
            if (a.empty())
                return list({});
            return a[0].type == Type::List ? a[0] : list({a[0]});
        }
        if (name == u"link" || name == u"file") {
            if (a.empty())
                return Value::null();
            const int target = fileOf(a[0]);
            if (name == u"file")
                return target >= 0 ? fileValue(target) : Value::null();
            Value v = linkTo(target, a.size() > 1 ? display(a[1], m_context) : display(a[0], m_context));
            return v;
        }
        if (name == u"max" || name == u"min") {
            std::optional<double> best;
            for (const Value &v : a) {
                if (const auto number = asNumber(v))
                    best = !best ? *number : name == u"max" ? std::max(*best, *number) : std::min(*best, *number);
            }
            return best ? Value::fromNumber(*best) : Value::null();
        }
        if (name == u"escapeHTML") {
            U out;
            for (char16_t c : a.empty() ? U() : display(a[0], m_context)) {
                switch (c) {
                case u'<': out += u"&lt;"; break;
                case u'>': out += u"&gt;"; break;
                case u'&': out += u"&amp;"; break;
                case u'"': out += u"&quot;"; break;
                default: out += c;
                }
            }
            return Value::fromString(out);
        }
        if (name == u"image" || name == u"icon")
            return a.empty() ? Value::null() : Value::fromString(display(a[0], m_context));
        return Value::error(u"Cannot find function \"" + name + u"\"");
    }

    // value / index (and acc) bound while a list's filter, map or reduce runs its expression.
    Value withLocals(const Node &expression, std::vector<std::pair<U, Value>> locals)
    {
        const auto saved = m_locals;
        for (auto &[k, v] : locals)
            m_locals[k] = std::move(v);
        Value result = eval(expression);
        m_locals = saved;
        return result;
    }

    Value method(const Value &target, const U &name, const Node &n)
    {
        // Methods taking an expression run it per item.
        if (target.type == Type::List && (name == u"filter" || name == u"map" || name == u"reduce")) {
            if (n.children.size() < 2)
                return Value::error(name + u"() needs an expression");
            const Node &expression = n.children[1];
            if (name == u"reduce") {
                Value acc = n.children.size() > 2 ? eval(n.children[2]) : Value::null();
                for (size_t i = 0; i < target.list.size(); ++i) {
                    acc = withLocals(expression, {{u"value", target.list[i]}, {u"index", Value::fromNumber(double(i))}, {u"acc", acc}});
                    if (acc.isError())
                        return acc;
                }
                return acc;
            }
            std::vector<Value> out;
            for (size_t i = 0; i < target.list.size(); ++i) {
                const Value r = withLocals(expression, {{u"value", target.list[i]}, {u"index", Value::fromNumber(double(i))}});
                if (r.isError())
                    return r;
                if (name == u"map")
                    out.push_back(r);
                else if (truthy(r))
                    out.push_back(target.list[i]);
            }
            return list(std::move(out));
        }
        std::vector<Value> a = args(n);
        for (const Value &v : a) {
            if (v.isError())
                return v;
        }
        const auto text = [&](size_t i) { return i < a.size() ? display(a[i], m_context) : U(); };
        const auto number = [&](size_t i, double fallback) {
            const auto v = i < a.size() ? asNumber(a[i]) : std::nullopt;
            return v ? *v : fallback;
        };
        const auto notFound = [&] {
            return Value::error(u"Cannot find function \"" + name + u"\" on type " + typeName(target.type));
        };

        // Any type.
        if (name == u"isEmpty")
            return Value::fromBool(isEmptyValue(target));
        if (name == u"isTruthy")
            return Value::fromBool(truthy(target));
        if (name == u"toString")
            return Value::fromString(display(target, m_context));
        if (name == u"isType") {
            const U wanted = lowered(text(0));
            const U actual = lowered(typeName(target.type));
            return Value::fromBool(wanted == actual || (wanted == u"bool" && actual == u"boolean"));
        }

        switch (target.type) {
        case Type::String: {
            const U &s = target.text;
            if (name == u"contains")
                return Value::fromBool(s.find(text(0)) != U::npos);
            if (name == u"containsAll" || name == u"containsAny") {
                const bool all = name == u"containsAll";
                for (size_t i = 0; i < a.size(); ++i) {
                    const bool has = s.find(text(i)) != U::npos;
                    if (all && !has)
                        return Value::fromBool(false);
                    if (!all && has)
                        return Value::fromBool(true);
                }
                return Value::fromBool(all);
            }
            if (name == u"startsWith")
                return Value::fromBool(s.rfind(text(0), 0) == 0);
            if (name == u"endsWith") {
                const U suffix = text(0);
                return Value::fromBool(s.size() >= suffix.size() && s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0);
            }
            if (name == u"lower")
                return Value::fromString(lowered(s));
            if (name == u"title") {
                U out = s;
                bool start = true;
                for (char16_t &c : out) {
                    if (start && c >= u'a' && c <= u'z')
                        c = char16_t(c - u'a' + u'A');
                    start = c == u' ' || c == u'-' || c == u'_';
                }
                return Value::fromString(out);
            }
            if (name == u"trim")
                return Value::fromString(trim(s));
            if (name == u"reverse")
                return Value::fromString(U(s.rbegin(), s.rend()));
            if (name == u"repeat") {
                U out;
                for (int i = 0; i < int(number(0, 0)) && out.size() < 100000; ++i)
                    out += s;
                return Value::fromString(out);
            }
            if (name == u"replace") {
                const U pattern = text(0);
                U out = s;
                if (!pattern.empty()) {
                    const size_t at = out.find(pattern);
                    if (at != U::npos)
                        out.replace(at, pattern.size(), text(1));
                }
                return Value::fromString(out);
            }
            if (name == u"slice") {
                long long start = (long long)number(0, 0), end = (long long)number(1, double(s.size()));
                const long long size = (long long)s.size();
                if (start < 0)
                    start = std::max(0LL, size + start);
                if (end < 0)
                    end = std::max(0LL, size + end);
                start = std::min(start, size);
                end = std::clamp(end, start, size);
                return Value::fromString(s.substr(size_t(start), size_t(end - start)));
            }
            if (name == u"split") {
                const U separator = text(0);
                std::vector<Value> parts;
                if (separator.empty()) {
                    for (char16_t c : s)
                        parts.push_back(Value::fromString(U(1, c)));
                } else {
                    size_t start = 0;
                    while (true) {
                        const size_t at = s.find(separator, start);
                        parts.push_back(Value::fromString(s.substr(start, at == U::npos ? U::npos : at - start)));
                        if (at == U::npos)
                            break;
                        start = at + separator.size();
                    }
                }
                return list(std::move(parts));
            }
            return notFound();
        }
        case Type::Number: {
            const double x = target.number;
            if (name == u"abs")
                return Value::fromNumber(std::abs(x));
            if (name == u"ceil")
                return Value::fromNumber(std::ceil(x));
            if (name == u"floor")
                return Value::fromNumber(std::floor(x));
            if (name == u"round") {
                const double scale = std::pow(10.0, number(0, 0));
                return Value::fromNumber(std::round(x * scale) / scale);
            }
            if (name == u"toFixed")
                return Value::fromString(fixed(x, int(number(0, 0))));
            return notFound();
        }
        case Type::Date: {
            if (name == u"date")
                return Value::fromDate(std::floor(target.number / 86400000) * 86400000, false);
            if (name == u"time")
                return Value::fromString(formatDate(target.number, u"HH:mm:ss"));
            if (name == u"format")
                return Value::fromString(formatDate(target.number, a.empty() ? V(u"YYYY-MM-DD") : V(text(0))));
            if (name == u"relative")
                return Value::fromString(relativeText(target.number, m_context.now));
            return notFound();
        }
        case Type::List: {
            const std::vector<Value> &items = target.list;
            const auto has = [&](const Value &wanted) {
                return std::any_of(items.begin(), items.end(), [&](const Value &item) { return equals(item, wanted) || truthy(compareValues(u"==", item, wanted)); });
            };
            if (name == u"contains")
                return Value::fromBool(!a.empty() && has(a[0]));
            if (name == u"containsAll")
                return Value::fromBool(std::all_of(a.begin(), a.end(), has));
            if (name == u"containsAny")
                return Value::fromBool(std::any_of(a.begin(), a.end(), has));
            if (name == u"join") {
                U out;
                const U separator = a.empty() ? U(u",") : text(0);
                for (size_t i = 0; i < items.size(); ++i)
                    out += (i ? separator : U()) + display(items[i], m_context);
                return Value::fromString(out);
            }
            if (name == u"reverse")
                return list(std::vector<Value>(items.rbegin(), items.rend()));
            if (name == u"unique") {
                std::vector<Value> out;
                for (const Value &item : items) {
                    if (std::none_of(out.begin(), out.end(), [&](const Value &seen) { return equals(seen, item); }))
                        out.push_back(item);
                }
                return list(std::move(out));
            }
            if (name == u"flat") {
                std::vector<Value> out;
                for (const Value &item : items) {
                    if (item.type == Type::List)
                        out.insert(out.end(), item.list.begin(), item.list.end());
                    else
                        out.push_back(item);
                }
                return list(std::move(out));
            }
            if (name == u"slice") {
                const long long size = (long long)items.size();
                long long start = (long long)number(0, 0), end = (long long)number(1, double(size));
                if (start < 0)
                    start = std::max(0LL, size + start);
                if (end < 0)
                    end = std::max(0LL, size + end);
                start = std::min(start, size);
                end = std::clamp(end, start, size);
                return list(std::vector<Value>(items.begin() + start, items.begin() + end));
            }
            if (name == u"sort") {
                std::vector<Value> out = items;
                std::stable_sort(out.begin(), out.end(), [&](const Value &x, const Value &y) { return truthy(compareValues(u"<", x, y)); });
                return list(std::move(out));
            }
            if (name == u"sum" || name == u"mean" || name == u"average" || name == u"min" || name == u"max") {
                std::vector<double> numbers;
                for (const Value &item : items) {
                    if (const auto n2 = asNumber(item))
                        numbers.push_back(*n2);
                }
                if (numbers.empty())
                    return Value::null();
                if (name == u"min")
                    return Value::fromNumber(*std::min_element(numbers.begin(), numbers.end()));
                if (name == u"max")
                    return Value::fromNumber(*std::max_element(numbers.begin(), numbers.end()));
                double sum = 0;
                for (double x : numbers)
                    sum += x;
                return Value::fromNumber(name == u"sum" ? sum : sum / double(numbers.size()));
            }
            return notFound();
        }
        case Type::File: {
            const File *f = fileAt(target.file);
            if (!f)
                return Value::null();
            if (name == u"asLink")
                return linkTo(target.file, f->basename);
            if (name == u"hasTag") {
                for (size_t i = 0; i < a.size(); ++i) {
                    U wanted = lowered(text(i));
                    if (!wanted.empty() && wanted[0] == u'#')
                        wanted.erase(0, 1);
                    for (const U &tag : f->tags) {
                        const U low = lowered(tag);
                        if (low == wanted || low.rfind(wanted + u"/", 0) == 0)
                            return Value::fromBool(true);
                    }
                }
                return Value::fromBool(false);
            }
            if (name == u"inFolder") {
                U folder = text(0);
                while (!folder.empty() && folder.back() == u'/')
                    folder.pop_back();
                return Value::fromBool(folder.empty() || f->folder == folder || f->folder.rfind(folder + u"/", 0) == 0);
            }
            if (name == u"hasProperty") {
                const U key = lowered(text(0));
                return Value::fromBool(std::any_of(f->properties.begin(), f->properties.end(),
                                                   [&](const auto &p) { return lowered(p.first) == key; }));
            }
            if (name == u"hasLink") {
                if (a.empty())
                    return Value::fromBool(false);
                const int wanted = fileOf(a[0]);
                for (size_t i = 0; i < f->links.size(); ++i) {
                    const int t = i < f->linkTargets.size() ? f->linkTargets[i] : -1;
                    if ((wanted >= 0 && t == wanted) || (wanted < 0 && f->links[i] == text(0)))
                        return Value::fromBool(true);
                }
                return Value::fromBool(false);
            }
            return notFound();
        }
        case Type::Link: {
            if (name == u"asFile")
                return target.file >= 0 ? fileValue(target.file) : Value::null();
            if (name == u"linksTo") {
                const File *f = fileAt(target.file);
                const int wanted = a.empty() ? -1 : fileOf(a[0]);
                return Value::fromBool(f && wanted >= 0
                                       && std::find(f->linkTargets.begin(), f->linkTargets.end(), wanted) != f->linkTargets.end());
            }
            return notFound();
        }
        case Type::Object: {
            if (name == u"keys") {
                std::vector<Value> keys;
                for (const auto &[k, v] : target.object)
                    keys.push_back(Value::fromString(k));
                return list(std::move(keys));
            }
            if (name == u"values") {
                std::vector<Value> values;
                for (const auto &[k, v] : target.object)
                    values.push_back(v);
                return list(std::move(values));
            }
            return notFound();
        }
        default:
            return notFound();
        }
    }

    const Context &m_context;
    const json::Value &m_base;
    int m_this = -1;
    int m_file = -1;
    std::map<U, Value> m_locals;
    std::set<U> m_active;
    std::map<U, Value> m_formulaCache;
    std::map<U, Parsed> m_parsed;
};

bool passes(Evaluator &evaluator, const json::Value &filter, int file, const json::Value &base, const Context &context)
{
    switch (filter.type) {
    case json::Value::Type::String:
        return truthy(evaluator.run(filter.string, file));
    case json::Value::Type::Bool:
        return filter.boolean;
    case json::Value::Type::Object: {
        for (const auto &[key, value] : filter.object) {
            const std::vector<json::Value> items = value.type == json::Value::Type::Array ? value.array : std::vector<json::Value>{value};
            if (key == u"and") {
                for (const json::Value &item : items) {
                    if (!passes(evaluator, item, file, base, context))
                        return false;
                }
            } else if (key == u"or") {
                bool any = items.empty();
                for (const json::Value &item : items)
                    any = any || passes(evaluator, item, file, base, context);
                if (!any)
                    return false;
            } else if (key == u"not") {
                for (const json::Value &item : items) {
                    if (passes(evaluator, item, file, base, context))
                        return false;
                }
            }
        }
        return true;
    }
    case json::Value::Type::Array:
        for (const json::Value &item : filter.array) {
            if (!passes(evaluator, item, file, base, context))
                return false;
        }
        return true;
    default:
        return true;
    }
}

// Sorting: nulls last, then by type, then by value.
int compareForSort(const Value &a, const Value &b, const Context &context)
{
    const bool na = isEmptyValue(a), nb = isEmptyValue(b);
    if (na || nb)
        return na == nb ? 0 : na ? 1 : -1;
    const auto rank = [](const Value &v) { return int(v.type); };
    if ((a.type == Type::Number || a.type == Type::Date || a.type == Type::Duration || a.type == Type::Bool)
        && a.type == b.type) {
        const double x = a.type == Type::Bool ? a.boolean : a.number;
        const double y = b.type == Type::Bool ? b.boolean : b.number;
        return x < y ? -1 : x > y ? 1 : 0;
    }
    if (rank(a) != rank(b) && !(a.type == Type::String || b.type == Type::String))
        return rank(a) < rank(b) ? -1 : 1;
    // Text: case-insensitive, numbers in it by value ("Note 2" before "Note 10").
    const U x = lowered(display(a, context)), y = lowered(display(b, context));
    size_t i = 0, j = 0;
    while (i < x.size() && j < y.size()) {
        const bool dx = x[i] >= u'0' && x[i] <= u'9', dy = y[j] >= u'0' && y[j] <= u'9';
        if (dx && dy) {
            size_t ei = i, ej = j;
            while (ei < x.size() && x[ei] >= u'0' && x[ei] <= u'9')
                ++ei;
            while (ej < y.size() && y[ej] >= u'0' && y[ej] <= u'9')
                ++ej;
            U nx = x.substr(i, ei - i), ny = y.substr(j, ej - j);
            while (nx.size() > 1 && nx[0] == u'0')
                nx.erase(0, 1);
            while (ny.size() > 1 && ny[0] == u'0')
                ny.erase(0, 1);
            if (nx.size() != ny.size())
                return nx.size() < ny.size() ? -1 : 1;
            if (nx != ny)
                return nx < ny ? -1 : 1;
            i = ei;
            j = ej;
            continue;
        }
        if (x[i] != y[j])
            return x[i] < y[j] ? -1 : 1;
        ++i;
        ++j;
    }
    return x.size() - i < y.size() - j ? -1 : x.size() - i > y.size() - j ? 1 : 0;
}

U defaultLabel(const U &id)
{
    if (id.rfind(u"file.", 0) == 0)
        return u"file " + id.substr(5);
    if (id.rfind(u"formula.", 0) == 0)
        return id.substr(8);
    if (id.rfind(u"note.", 0) == 0)
        return id.substr(5);
    return id;
}

U summarize(const U &kind, const std::vector<Value> &values, const json::Value &base, const Context &context)
{
    std::vector<double> numbers;
    std::vector<double> dates;
    for (const Value &v : values) {
        if (v.type == Type::Number)
            numbers.push_back(v.number);
        else if (v.type == Type::Date)
            dates.push_back(v.number);
    }
    const auto num = [](double x) { return Value::fromNumber(std::round(x * 1000) / 1000); };
    const U k = lowered(kind);
    if (k == u"average" || k == u"mean") {
        if (numbers.empty())
            return {};
        double sum = 0;
        for (double x : numbers)
            sum += x;
        return display(num(sum / double(numbers.size())), context);
    }
    if (k == u"sum") {
        double sum = 0;
        for (double x : numbers)
            sum += x;
        return numbers.empty() ? U() : display(num(sum), context);
    }
    if (k == u"min" || k == u"max") {
        if (numbers.empty())
            return {};
        return display(num(k == u"min" ? *std::min_element(numbers.begin(), numbers.end())
                                       : *std::max_element(numbers.begin(), numbers.end())),
                       context);
    }
    if (k == u"range") {
        if (numbers.empty())
            return {};
        return display(num(*std::max_element(numbers.begin(), numbers.end()) - *std::min_element(numbers.begin(), numbers.end())), context);
    }
    if (k == u"median") {
        if (numbers.empty())
            return {};
        std::sort(numbers.begin(), numbers.end());
        const size_t m = numbers.size() / 2;
        return display(num(numbers.size() % 2 ? numbers[m] : (numbers[m - 1] + numbers[m]) / 2), context);
    }
    if (k == u"stddev") {
        if (numbers.empty())
            return {};
        double mean = 0;
        for (double x : numbers)
            mean += x;
        mean /= double(numbers.size());
        double var = 0;
        for (double x : numbers)
            var += (x - mean) * (x - mean);
        return display(num(std::sqrt(var / double(numbers.size()))), context);
    }
    if (k == u"earliest" || k == u"latest") {
        if (dates.empty())
            return {};
        const double ms = k == u"earliest" ? *std::min_element(dates.begin(), dates.end()) : *std::max_element(dates.begin(), dates.end());
        return display(Value::fromDate(ms, false), context);
    }
    if (k == u"checked" || k == u"unchecked") {
        int count = 0;
        for (const Value &v : values)
            count += v.type == Type::Bool && v.boolean == (k == u"checked");
        return ascii(std::to_string(count));
    }
    if (k == u"empty" || k == u"filled") {
        int count = 0;
        for (const Value &v : values)
            count += isEmptyValue(v) == (k == u"empty");
        return ascii(std::to_string(count));
    }
    if (k == u"unique") {
        std::set<U> seen;
        for (const Value &v : values) {
            if (!isEmptyValue(v))
                seen.insert(display(v, context));
        }
        return ascii(std::to_string(seen.size()));
    }
    // A summary formula of the base: `values` is the column.
    if (const json::Value *custom = base.find(u"summaries"); custom && custom->find(kind)
        && custom->find(kind)->type == json::Value::Type::String) {
        Value list;
        list.type = Type::List;
        list.list = values;
        // Bound through a one-item trick: evaluate with `values` as a local via a list map.
        const U expression = custom->find(kind)->string;
        Context copy = context;
        File holder;
        holder.properties.emplace_back(u"values", list);
        copy.files.push_back(holder);
        Evaluator evaluator(copy, base);
        return display(evaluator.run(expression, int(copy.files.size()) - 1), context);
    }
    return {};
}

} // namespace

// --- Public functions ---

double dateFromParts(int year, int month, int day, int hour, int minute, int second, int ms)
{
    return double(daysFromCivil(year, unsigned(month), unsigned(day))) * 86400000.0 + hour * 3600000.0 + minute * 60000.0
        + second * 1000.0 + ms;
}

bool parseDate(std::u16string_view text, double *ms, bool *hasTime)
{
    const U t = trim(text);
    const auto digits = [&](size_t at, size_t count, int *out) {
        if (at + count > t.size())
            return false;
        int v = 0;
        for (size_t i = at; i < at + count; ++i) {
            if (t[i] < u'0' || t[i] > u'9')
                return false;
            v = v * 10 + (t[i] - u'0');
        }
        *out = v;
        return true;
    };
    int y = 0, mo = 0, d = 0, h = 0, mi = 0, s = 0;
    if (!digits(0, 4, &y) || t.size() < 10 || t[4] != u'-' || !digits(5, 2, &mo) || t[7] != u'-' || !digits(8, 2, &d))
        return false;
    if (mo < 1 || mo > 12 || d < 1 || d > 31)
        return false;
    bool time = false;
    if (t.size() > 10) {
        if ((t[10] != u'T' && t[10] != u' ') || !digits(11, 2, &h) || t.size() < 16 || t[13] != u':' || !digits(14, 2, &mi))
            return false;
        if (t.size() >= 19 && t[16] == u':')
            digits(17, 2, &s);
        time = true;
    }
    *ms = dateFromParts(y, mo, d, h, mi, s);
    if (hasTime)
        *hasTime = time;
    return true;
}

Value propertyValue(const std::vector<std::u16string> &values, bool isList, std::u16string_view type)
{
    const auto one = [&](const U &raw) -> Value {
        const U text = trim(raw);
        if (text.size() > 4 && text.rfind(u"[[", 0) == 0 && text.compare(text.size() - 2, 2, u"]]") == 0) {
            Value link;
            link.type = Type::Link;
            U target = text.substr(2, text.size() - 4);
            const size_t bar = target.find(u'|');
            if (bar != U::npos)
                target = target.substr(0, bar);
            link.text = target;
            return link;
        }
        if (type == u"number" || type == u"text" || type == u"tags" || type == u"list" || type == u"checkbox"
            || type == u"date" || type == u"datetime") {
            if (type == u"number") {
                if (const auto n = asNumber(Value::fromString(text)))
                    return Value::fromNumber(*n);
            } else if (type == u"checkbox") {
                return Value::fromBool(lowered(text) == u"true");
            } else if (type == u"date" || type == u"datetime") {
                double ms = 0;
                bool time = false;
                if (parseDate(text, &ms, &time))
                    return Value::fromDate(ms, time);
            }
            if (type != u"number")
                return text.empty() ? Value::null() : Value::fromString(text);
        }
        return text.empty() ? Value::null() : Value::fromString(text);
    };
    if (isList) {
        Value v;
        v.type = Type::List;
        for (const U &item : values)
            v.list.push_back(one(item));
        return v;
    }
    return values.empty() ? Value::null() : one(values.front());
}

std::u16string display(const Value &value, const Context &context)
{
    switch (value.type) {
    case Type::Null:
        return {};
    case Type::Bool:
        return value.boolean ? u"true" : u"false";
    case Type::Number:
        return numberText(value.number);
    case Type::String:
    case Type::Error:
        return value.text;
    case Type::Date:
        return formatDate(value.number, value.hasTime ? V(u"YYYY-MM-DD HH:mm") : V(u"YYYY-MM-DD"));
    case Type::Duration:
        return durationText(value.number);
    case Type::List: {
        U out;
        for (size_t i = 0; i < value.list.size(); ++i)
            out += (i ? u", " : u"") + display(value.list[i], context);
        return out;
    }
    case Type::Link:
        if (value.file >= 0 && size_t(value.file) < context.files.size()) {
            const U &target = value.text;
            const File &f = context.files[size_t(value.file)];
            return target.find(u'/') == U::npos && target.find(u'.') == U::npos ? target : f.basename;
        }
        return value.text;
    case Type::File:
        return value.file >= 0 && size_t(value.file) < context.files.size() ? context.files[size_t(value.file)].basename : U();
    case Type::Object: {
        U out = u"{";
        for (size_t i = 0; i < value.object.size(); ++i)
            out += (i ? u", " : u"") + value.object[i].first + u": " + display(value.object[i].second, context);
        return out + u"}";
    }
    }
    return {};
}

void Context::resolveLinks()
{
    const auto byDefault = [this](std::u16string_view target, int) {
        U t(target);
        const size_t hash = t.find(u'#');
        if (hash != U::npos)
            t = t.substr(0, hash);
        const U low = lowered(t);
        for (size_t i = 0; i < files.size(); ++i) {
            const File &f = files[i];
            if (lowered(f.path) == low || lowered(f.path) == low + u".md" || lowered(f.basename) == low || lowered(f.name) == low)
                return int(i);
        }
        return -1;
    };
    backlinks.assign(files.size(), {});
    for (size_t i = 0; i < files.size(); ++i) {
        File &f = files[i];
        f.linkTargets.clear();
        for (const U &link : f.links) {
            const int target = resolve ? resolve(link, int(i)) : byDefault(link, int(i));
            f.linkTargets.push_back(target);
            if (target >= 0 && size_t(target) != i
                && std::find(backlinks[size_t(target)].begin(), backlinks[size_t(target)].end(), int(i)) == backlinks[size_t(target)].end())
                backlinks[size_t(target)].push_back(int(i));
        }
        // Links in properties count too.
        for (auto &[key, value] : f.properties) {
            const auto visit = [&](Value &v) {
                if (v.type == Type::Link) {
                    v.file = resolve ? resolve(v.text, int(i)) : byDefault(v.text, int(i));
                    f.links.push_back(v.text);
                    f.linkTargets.push_back(v.file);
                    if (v.file >= 0 && size_t(v.file) != i
                        && std::find(backlinks[size_t(v.file)].begin(), backlinks[size_t(v.file)].end(), int(i)) == backlinks[size_t(v.file)].end())
                        backlinks[size_t(v.file)].push_back(int(i));
                }
            };
            if (value.type == Type::List)
                for (Value &item : value.list)
                    visit(item);
            else
                visit(value);
        }
    }
    if (!resolve)
        resolve = byDefault;
}

std::u16string normalizedId(std::u16string_view id)
{
    const U t = trim(id);
    if (t.rfind(u"file.", 0) == 0 || t.rfind(u"formula.", 0) == 0 || t.rfind(u"note.", 0) == 0)
        return t;
    return u"note." + t;
}

std::vector<std::u16string> viewNames(const json::Value &base)
{
    std::vector<U> names;
    if (const json::Value *views = base.find(u"views"); views && views->type == json::Value::Type::Array) {
        for (const json::Value &view : views->array) {
            const json::Value *name = view.find(u"name");
            names.push_back(name && name->type == json::Value::Type::String ? name->string : U(u"Table"));
        }
    }
    if (names.empty())
        names.push_back(u"Table");
    return names;
}

Value evaluate(std::u16string_view expression, const json::Value &base, int file, const Context &context, int thisFile)
{
    Evaluator evaluator(context, base, thisFile);
    return evaluator.run(expression, file);
}

ViewResult run(const json::Value &base, int viewIndex, const Context &context, int thisFile)
{
    ViewResult result;
    if (base.type != json::Value::Type::Object && base.type != json::Value::Type::Null) {
        result.error = u"The base isn't a set of \"key: value\" settings.";
        return result;
    }
    static const json::Value none;
    const json::Value *views = base.find(u"views");
    const json::Value &view = views && views->type == json::Value::Type::Array && viewIndex >= 0
            && size_t(viewIndex) < views->array.size()
        ? views->array[size_t(viewIndex)]
        : none;
    if (const json::Value *type = view.find(u"type"); type && type->type == json::Value::Type::String)
        result.type = type->string;
    result.name = viewNames(base)[size_t(std::clamp(viewIndex, 0, int(viewNames(base).size()) - 1))];

    // Columns.
    std::vector<U> ids;
    if (const json::Value *order = view.find(u"order"); order && order->type == json::Value::Type::Array) {
        for (const json::Value &id : order->array) {
            if (id.type == json::Value::Type::String)
                ids.push_back(id.string);
        }
    }
    if (ids.empty())
        ids.push_back(u"file.name");
    const json::Value *properties = base.find(u"properties");
    for (const U &id : ids) {
        Column column;
        column.id = normalizedId(id);
        column.label = defaultLabel(column.id);
        for (const U &key : {id, column.id}) {
            const json::Value *settings = properties ? properties->find(key) : nullptr;
            const json::Value *name = settings ? settings->find(u"displayName") : nullptr;
            if (name && name->type == json::Value::Type::String && !name->string.empty())
                column.label = name->string;
        }
        result.columns.push_back(column);
    }
    if (const json::Value *image = view.find(u"image"); image && image->type == json::Value::Type::String)
        result.imageProperty = normalizedId(image->string);

    // Rows: every file passing the base's filters and the view's.
    Evaluator evaluator(context, base, thisFile);
    const json::Value *baseFilters = base.find(u"filters");
    const json::Value *viewFilters = view.find(u"filters");
    std::vector<Row> rows;
    for (size_t i = 0; i < context.files.size(); ++i) {
        if (baseFilters && !passes(evaluator, *baseFilters, int(i), base, context))
            continue;
        if (viewFilters && !passes(evaluator, *viewFilters, int(i), base, context))
            continue;
        Row row;
        row.file = int(i);
        for (const Column &column : result.columns)
            row.cells.push_back(evaluator.property(int(i), column.id));
        rows.push_back(std::move(row));
    }

    // Sorting: the view's keys, then the file name.
    struct Key {
        U id;
        bool descending;
    };
    std::vector<Key> keys;
    if (const json::Value *sort = view.find(u"sort"); sort && sort->type == json::Value::Type::Array) {
        for (const json::Value &entry : sort->array) {
            const json::Value *property = entry.find(u"property");
            const json::Value *direction = entry.find(u"direction");
            if (property && property->type == json::Value::Type::String)
                keys.push_back({normalizedId(property->string),
                                direction && direction->type == json::Value::Type::String && lowered(direction->string) == u"desc"});
        }
    }
    keys.push_back({u"file.name", false});
    std::map<std::pair<int, U>, Value> sortValues;
    const auto valueFor = [&](int file, const U &id) -> const Value & {
        auto it = sortValues.find({file, id});
        if (it == sortValues.end())
            it = sortValues.emplace(std::pair{file, id}, evaluator.property(file, id)).first;
        return it->second;
    };
    std::stable_sort(rows.begin(), rows.end(), [&](const Row &a, const Row &b) {
        for (const Key &key : keys) {
            const Value &x = valueFor(a.file, key.id);
            const Value &y = valueFor(b.file, key.id);
            int c = compareForSort(x, y, context);
            // Empty values stay last in both directions.
            if (key.descending && !isEmptyValue(x) && !isEmptyValue(y))
                c = -c;
            if (c != 0)
                return c < 0;
        }
        return false;
    });
    result.total = int(rows.size());
    if (const json::Value *limit = view.find(u"limit"); limit && limit->type == json::Value::Type::Number && limit->number >= 0
        && rows.size() > size_t(limit->number))
        rows.resize(size_t(limit->number));

    // Summaries of the columns, over the rows shown.
    result.summaries.assign(result.columns.size(), U());
    if (const json::Value *summaries = view.find(u"summaries"); summaries && summaries->type == json::Value::Type::Object) {
        for (size_t c = 0; c < result.columns.size(); ++c) {
            for (const auto &[key, kind] : summaries->object) {
                if (normalizedId(key) != result.columns[c].id || kind.type != json::Value::Type::String)
                    continue;
                std::vector<Value> values;
                for (const Row &row : rows)
                    values.push_back(row.cells[c]);
                result.summaries[c] = summarize(kind.string, values, base, context);
            }
        }
    }

    // Groups.
    const json::Value *groupBy = view.find(u"groupBy");
    const json::Value *groupProperty = groupBy ? groupBy->find(u"property") : nullptr;
    if (!groupProperty || groupProperty->type != json::Value::Type::String) {
        result.groups.push_back({Value::null(), std::move(rows)});
        return result;
    }
    const U groupId = normalizedId(groupProperty->string);
    const json::Value *groupDirection = groupBy->find(u"direction");
    const bool descending = groupDirection && groupDirection->type == json::Value::Type::String
        && lowered(groupDirection->string) == u"desc";
    for (Row &row : rows) {
        const Value key = evaluator.property(row.file, groupId);
        const U text = display(key, context);
        auto group = std::find_if(result.groups.begin(), result.groups.end(),
                                  [&](const Group &g) { return display(g.key, context) == text; });
        if (group == result.groups.end()) {
            result.groups.push_back({key, {}});
            group = result.groups.end() - 1;
        }
        group->rows.push_back(std::move(row));
    }
    std::stable_sort(result.groups.begin(), result.groups.end(), [&](const Group &a, const Group &b) {
        const int c = compareForSort(a.key, b.key, context);
        if (isEmptyValue(a.key) || isEmptyValue(b.key))
            return c < 0;
        return descending ? c > 0 : c < 0;
    });
    return result;
}

} // namespace bases
