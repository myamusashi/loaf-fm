#include "QuickLookHighlighter.hpp"

#include "qregularexpression.h"
#include "qstringlist.h"

#include <algorithm>
#include <array>
#include <span>
#include <string_view>

namespace loaf {

    namespace {

        constexpr qsizetype kMaxCodeLines     = 800;
        constexpr qsizetype kMaxHighlightSize = 65536;

        void                appendColorSpan(QString& out, QStringView color, QStringView text, bool bold = false) {
            out += QLatin1StringView("<font color=\"");
            out += color;
            if (bold)
                out += QLatin1StringView("\" weight=\"bold\">");
            else
                out += QLatin1StringView("\">");
            appendEscapedQuickLookHtml(out, text);
            out += QLatin1StringView("</font>");
        }

        template <typename... Words>
        consteval std::array<std::string_view, sizeof...(Words)> makeSortedKeywords(Words... words) {
            std::array<std::string_view, sizeof...(Words)> arr{std::string_view(words)...};
            std::ranges::sort(arr);
            return arr;
        }

        constexpr auto kCommonKeywords = makeSortedKeywords("if", "else", "for", "while", "return", "function", "class", "const", "let", "var", "new", "this", "null", "true",
                                                            "false", "import", "from", "export", "default", "switch", "case", "break", "continue", "do", "try", "catch", "finally",
                                                            "throw", "async", "await", "typeof", "instanceof", "extends", "super", "static", "public", "private", "protected",
                                                            "interface", "enum", "implements", "package", "void", "int", "float", "double", "char", "bool", "string", "boolean");

        constexpr auto kRustKeywords = makeSortedKeywords("fn", "let", "mut", "const", "static", "struct", "enum", "impl", "trait", "pub", "use", "mod", "match", "if", "else",
                                                          "for", "while", "loop", "return", "where", "ref", "self", "Self", "crate", "as", "in", "break", "continue", "unsafe",
                                                          "move", "dyn", "box", "async", "await", "Some", "None", "Ok", "Err", "true", "false", "type");

        constexpr auto kPythonKeywords =
            makeSortedKeywords("def", "class", "return", "if", "elif", "else", "for", "while", "import", "from", "as", "with", "try", "except", "finally", "raise", "lambda",
                               "None", "True", "False", "and", "or", "not", "in", "is", "pass", "yield", "async", "await", "global", "nonlocal", "assert", "del", "match", "case");

        constexpr auto kJavascriptKeywords =
            makeSortedKeywords("if", "else", "for", "while", "return", "function", "class", "const", "let", "var", "new", "this", "null", "true", "false", "import", "from",
                               "export", "default", "switch", "case", "break", "continue", "do", "try", "catch", "finally", "throw", "async", "await", "typeof", "instanceof",
                               "extends", "super", "static", "public", "private", "protected", "interface", "enum", "implements", "package", "void", "int", "float", "double",
                               "char", "bool", "string", "boolean", "undefined", "NaN", "Infinity", "of", "yield");

        constexpr auto kTypescriptKeywords =
            makeSortedKeywords("if", "else", "for", "while", "return", "function", "class", "const", "let", "var", "new", "this", "null", "true", "false", "import", "from",
                               "export", "default", "switch", "case", "break", "continue", "do", "try", "catch", "finally", "throw", "async", "await", "typeof", "instanceof",
                               "extends", "super", "static", "public", "private", "protected", "interface", "enum", "implements", "package", "void", "int", "float", "double",
                               "char", "bool", "string", "boolean", "type", "readonly", "declare", "namespace", "keyof", "infer", "unknown", "never", "any", "satisfies", "as");

        constexpr auto kCppKeywords = makeSortedKeywords(
            "if", "else", "for", "while", "return", "function", "class", "const", "let", "var", "new", "this", "null", "true", "false", "import", "from", "export", "default",
            "switch", "case", "break", "continue", "do", "try", "catch", "finally", "throw", "static", "public", "private", "protected", "enum", "void", "int", "float", "double",
            "char", "bool", "include", "define", "ifdef", "ifndef", "endif", "pragma", "size_t", "typedef", "struct", "union", "namespace", "template", "typename", "operator",
            "using", "virtual", "override", "delete", "nullptr", "sizeof", "auto", "constexpr", "noexcept", "inline", "extern", "volatile", "register", "signed", "unsigned");

        constexpr auto kJavaKeywords = makeSortedKeywords(
            "if", "else", "for", "while", "return", "class", "const", "new", "this", "null", "true", "false", "import", "switch", "case", "break", "continue", "do", "try", "catch",
            "finally", "throw", "static", "public", "private", "protected", "interface", "enum", "implements", "package", "void", "int", "long", "double", "float", "boolean",
            "char", "byte", "short", "abstract", "extends", "throws", "synchronized", "native", "final", "transient", "volatile", "record", "sealed", "permits");

        constexpr auto kGoKeywords =
            makeSortedKeywords("package", "import", "func", "var", "const", "type", "struct", "interface", "map", "chan", "go", "defer", "if", "else", "for", "range", "return",
                               "switch", "case", "break", "continue", "select", "fallthrough", "default", "nil", "true", "false");

        constexpr auto kShellKeywords = makeSortedKeywords("if", "then", "else", "elif", "fi", "for", "while", "do", "done", "case", "esac", "function", "return", "export",
                                                           "local", "readonly", "source", "echo", "cd", "exit", "set", "unset", "in", "select", "trap");

        constexpr auto kNixKeywords = makeSortedKeywords("if", "then", "else", "let", "in", "rec", "inherit", "with", "import", "builtins", "true", "false", "null", "or", "and");

        constexpr auto kLuaKeywords = makeSortedKeywords("function", "local", "end", "if", "then", "elseif", "else", "for", "while", "do", "return", "break", "repeat", "until",
                                                         "nil", "true", "false", "and", "or", "not", "in");

        constexpr auto kSqlKeywords = makeSortedKeywords("select", "from", "where", "insert", "into", "values", "update", "set", "delete", "create", "table", "drop", "alter",
                                                         "index", "join", "inner", "left", "right", "outer", "on", "group", "by", "order", "having", "limit", "offset", "union",
                                                         "distinct", "as", "and", "or", "not", "null", "primary", "key", "foreign", "references", "default");

        constexpr auto kCssKeywords =
            makeSortedKeywords("important", "media", "supports", "keyframes", "import", "charset", "font-face", "root", "inherit", "initial", "unset", "from", "to");

        constexpr auto kYamlKeywords = makeSortedKeywords("true", "false", "null", "yes", "no");
        constexpr auto kJsonKeywords = makeSortedKeywords("true", "false", "null");

        constexpr auto kRubyKeywords =
            makeSortedKeywords("def", "end", "class", "module", "if", "elsif", "else", "unless", "while", "until", "do", "return", "yield", "begin", "rescue", "ensure", "raise",
                               "require", "include", "extend", "attr_reader", "attr_writer", "attr_accessor", "self", "nil", "true", "false", "and", "or", "not", "in", "then");

        constexpr auto kPerlKeywords =
            makeSortedKeywords("my", "our", "local", "sub", "use", "require", "package", "return", "if", "elsif", "else", "unless", "while", "until", "for", "foreach", "do",
                               "next", "last", "redo", "goto", "die", "warn", "print", "say", "chomp", "chop", "shift", "unshift", "push", "pop", "splice", "scalar", "defined",
                               "exists", "delete", "bless", "ref", "undef", "and", "or", "not", "eq", "ne", "lt", "gt", "le", "ge");

        std::span<const std::string_view> keywordsForLanguage(QStringView language) {
            if (language == QLatin1StringView("rust"))
                return kRustKeywords;
            if (language == QLatin1StringView("python"))
                return kPythonKeywords;
            if (language == QLatin1StringView("javascript"))
                return kJavascriptKeywords;
            if (language == QLatin1StringView("typescript"))
                return kTypescriptKeywords;
            if (language == QLatin1StringView("c") || language == QLatin1StringView("cpp"))
                return kCppKeywords;
            if (language == QLatin1StringView("java"))
                return kJavaKeywords;
            if (language == QLatin1StringView("go"))
                return kGoKeywords;
            if (language == QLatin1StringView("shell"))
                return kShellKeywords;
            if (language == QLatin1StringView("nix"))
                return kNixKeywords;
            if (language == QLatin1StringView("lua"))
                return kLuaKeywords;
            if (language == QLatin1StringView("sql"))
                return kSqlKeywords;
            if (language == QLatin1StringView("css"))
                return kCssKeywords;
            if (language == QLatin1StringView("yaml"))
                return kYamlKeywords;
            if (language == QLatin1StringView("json"))
                return kJsonKeywords;
            if (language == QLatin1StringView("ruby"))
                return kRubyKeywords;
            if (language == QLatin1StringView("perl"))
                return kPerlKeywords;
            return kCommonKeywords;
        }

        bool isKeyword(std::span<const std::string_view> keywords, QStringView token) {
            constexpr qsizetype kMaxKeywordLen = 16;
            if (token.isEmpty() || token.size() > kMaxKeywordLen)
                return false;
            std::array<char, static_cast<std::size_t>(kMaxKeywordLen)> buf{};
            for (qsizetype i = 0; i < token.size(); ++i) {
                const char16_t ch = token.at(i).unicode();
                if (ch > 0x7FU)
                    return false;
                buf[static_cast<std::size_t>(i)] = static_cast<char>(ch);
            }
            return std::ranges::binary_search(keywords, std::string_view(buf.data(), static_cast<std::size_t>(token.size())));
        }

        bool isPascalCaseIdentifier(QStringView token) {
            if (token.isEmpty())
                return false;
            const char16_t first = token.at(0).unicode();
            if (first < u'A' || first > u'Z')
                return false;
            for (qsizetype i = 1; i < token.size(); ++i) {
                const char16_t ch = token.at(i).unicode();
                const bool     ok = (ch >= u'A' && ch <= u'Z') || (ch >= u'a' && ch <= u'z') || (ch >= u'0' && ch <= u'9') || ch == u'_';
                if (!ok)
                    return false;
            }
            return true;
        }

        QString highlightDiff(const QString& code, const QVariantMap& colors) {
            const QString     cMuted   = colors.value(QStringLiteral("textMuted"), colors.value(QStringLiteral("muted"), QStringLiteral("#888888"))).toString();
            const QString     cPrimary = colors.value(QStringLiteral("primary"), QStringLiteral("#d0bcff")).toString();
            const QString     cAdd     = colors.value(QStringLiteral("string"), QStringLiteral("#98c379")).toString();
            const QString     cDel     = colors.value(QStringLiteral("danger"), QStringLiteral("#e8a191")).toString();
            const QStringList lines    = code.split(QLatin1Char('\n'));
            QString           out;
            out.reserve(code.size() * 2);
            for (qsizetype i = 0; i < lines.size(); ++i) {
                if (i > 0)
                    out += QLatin1Char('\n');
                const QString& line = lines.at(i);
                if (line.startsWith(QLatin1StringView("+++")) || line.startsWith(QLatin1StringView("---")))
                    appendColorSpan(out, cMuted, line);
                else if (line.startsWith(QLatin1StringView("@@")))
                    appendColorSpan(out, cPrimary, line, true);
                else if (line.startsWith(QLatin1Char('+')))
                    appendColorSpan(out, cAdd, line);
                else if (line.startsWith(QLatin1Char('-')))
                    appendColorSpan(out, cDel, line);
                else
                    appendEscapedQuickLookHtml(out, line);
            }
            return out;
        }

        QString highlightCode(const QString& code, const QString& language, const QVariantMap& colors) {
            if (language == QLatin1StringView("diff"))
                return highlightDiff(code, colors);

            const auto    keywords = keywordsForLanguage(language);
            const QString cComment = colors.value(QStringLiteral("textMuted"), colors.value(QStringLiteral("comment"), QStringLiteral("#888888"))).toString();
            const QString cString  = colors.value(QStringLiteral("string"), QStringLiteral("#98c379")).toString();
            const QString cNumber  = colors.value(QStringLiteral("number"), QStringLiteral("#d19a66")).toString();
            const QString cKeyword = colors.value(QStringLiteral("keyword"), QStringLiteral("#c678dd")).toString();
            const QString cType    = colors.value(QStringLiteral("codeFg"), colors.value(QStringLiteral("secondary"), cNumber)).toString();
            const QString cFn      = colors.value(QStringLiteral("primary"), QStringLiteral("#d0bcff")).toString();

            const bool    isHashLang = (language == QLatin1StringView("python") || language == QLatin1StringView("shell") || language == QLatin1StringView("nix") ||
                                     language == QLatin1StringView("yaml") || language == QLatin1StringView("json") || language == QLatin1StringView("perl"));
            const bool    isMarkup   = (language == QLatin1StringView("markup") || language == QLatin1StringView("html") || language == QLatin1StringView("xml") ||
                                   language == QLatin1StringView("svg") || language == QLatin1StringView("qml"));
            const bool    isCss      = (language == QLatin1StringView("css"));
            const bool    isAsm      = (language == QLatin1StringView("asm"));

            static const QRegularExpression kHashRe(
                QStringLiteral(
                    R"((^#!.*|#[^\n]*)|("""[\s\S]*?"""|'''[\s\S]*?'''|"(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*')|(\b0x[0-9a-fA-F_]+\b|\b0b[01_]+\b|\b\d[\d_]*(?:\.\d[\d_]*)?\b)|(\b[A-Za-z_][A-Za-z0-9_]*\b))"),
                QRegularExpression::MultilineOption);
            static const QRegularExpression kMarkupRe(
                QStringLiteral(
                    R"((<!--[\s\S]*?-->|//[^\n]*)|("(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*')|(\b\d+(?:\.\d+)?\b)|(</?[A-Za-z][A-Za-z0-9:._-]*|/?>|[A-Za-z_:][A-Za-z0-9:._-]*(?=\s*=))|(\b[A-Za-z_][A-Za-z0-9_]*\b))"),
                QRegularExpression::MultilineOption);
            static const QRegularExpression kCssRe(
                QStringLiteral(
                    R"((/\*[\s\S]*?\*/)|("(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*')|(\b\d+(?:\.\d+)?(?:px|em|rem|%|vh|vw|s|ms|deg|fr)?\b|#[0-9a-fA-F]{3,8}\b)|(@[A-Za-z_-]+)|(\b[A-Za-z_-][A-Za-z0-9_-]*\b))"),
                QRegularExpression::MultilineOption);
            static const QRegularExpression kAsmRe(
                QStringLiteral(R"((;[^\n]*|#[^\n]*)|("(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*')|(\b0x[0-9a-fA-F]+\b|\$[0-9a-fA-F]+\b|\b\d+\b)|(\b[A-Za-z_.$][A-Za-z0-9_.$]*\b))"),
                QRegularExpression::MultilineOption);
            static const QRegularExpression kDefaultRe(
                QStringLiteral(
                    R"((/\*[\s\S]*?\*/|//[^\n]*|<!--[\s\S]*?-->)|("(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*'|`(?:\\.|[^`\\])*`)|(\b0x[0-9a-fA-F_]+\b|\b0b[01_]+\b|\b\d[\d_]*(?:\.\d[\d_]*)?(?:px|ms|s)?\b)|(@[A-Za-z_][A-Za-z0-9_.]*|#![^\n]*|#\[[^\]\n]*\])|(\b[A-Za-z_][A-Za-z0-9_]*\b))"),
                QRegularExpression::MultilineOption);

            const QRegularExpression& re = isHashLang ? kHashRe : (isMarkup ? kMarkupRe : (isCss ? kCssRe : (isAsm ? kAsmRe : kDefaultRe)));
            const QStringView         codeView(code);
            QString                   out;
            out.reserve(code.size() * 2);
            qsizetype last = 0;
            auto      it   = re.globalMatchView(codeView);
            while (it.hasNext()) {
                const QRegularExpressionMatch m = it.next();
                if (m.capturedStart() > last)
                    appendEscapedQuickLookHtml(out, codeView.sliced(last, m.capturedStart() - last));

                const QStringView token = m.capturedView(0);
                if (!m.capturedView(1).isEmpty()) {
                    appendColorSpan(out, cComment, token);
                } else if (!m.capturedView(2).isEmpty()) {
                    appendColorSpan(out, cString, token);
                } else if (!m.capturedView(3).isEmpty()) {
                    appendColorSpan(out, cNumber, token);
                } else if (isMarkup) {
                    if (!m.capturedView(4).isEmpty())
                        appendColorSpan(out, cKeyword, token, true);
                    else if (!m.capturedView(5).isEmpty())
                        appendColorSpan(out, isKeyword(keywords, token) ? cKeyword : cType, token, isKeyword(keywords, token));
                    else
                        appendEscapedQuickLookHtml(out, token);
                } else if (isCss) {
                    if (!m.capturedView(4).isEmpty())
                        appendColorSpan(out, cType, token);
                    else if (!m.capturedView(5).isEmpty() && isKeyword(keywords, token))
                        appendColorSpan(out, cKeyword, token, true);
                    else
                        appendEscapedQuickLookHtml(out, token);
                } else if (isHashLang || isAsm) {
                    if (!m.capturedView(4).isEmpty()) {
                        if (isKeyword(keywords, token))
                            appendColorSpan(out, cKeyword, token, true);
                        else if (isPascalCaseIdentifier(token))
                            appendColorSpan(out, cType, token);
                        else if (m.capturedEnd() < codeView.size() && codeView.at(m.capturedEnd()) == QLatin1Char('('))
                            appendColorSpan(out, cFn, token);
                        else
                            appendEscapedQuickLookHtml(out, token);
                    } else {
                        appendEscapedQuickLookHtml(out, token);
                    }
                } else {
                    if (!m.capturedView(4).isEmpty()) {
                        appendColorSpan(out, cType, token);
                    } else if (!m.capturedView(5).isEmpty()) {
                        if (isKeyword(keywords, token))
                            appendColorSpan(out, cKeyword, token, true);
                        else if (isPascalCaseIdentifier(token))
                            appendColorSpan(out, cType, token);
                        else if (m.capturedEnd() < codeView.size() && codeView.at(m.capturedEnd()) == QLatin1Char('('))
                            appendColorSpan(out, cFn, token);
                        else
                            appendEscapedQuickLookHtml(out, token);
                    } else {
                        appendEscapedQuickLookHtml(out, token);
                    }
                }
                last = m.capturedEnd();
            }
            if (last < codeView.size())
                appendEscapedQuickLookHtml(out, codeView.sliced(last));
            return out;
        }

        QStringList splitHighlightedLines(const QString& html) {
            static const QRegularExpression kFontTagRe(QStringLiteral(R"(<font\b[^>]*>|</font>)"));
            QStringList                     parts = html.split(QLatin1Char('\n'));
            QString                         openTag;
            for (QString& line : parts) {
                if (!openTag.isEmpty())
                    line.prepend(openTag);
                QStringList stack;
                auto        it = kFontTagRe.globalMatch(line);
                while (it.hasNext()) {
                    const QString tag = it.next().captured(0);
                    if (tag.size() > 1 && tag.at(1) == QLatin1Char('/')) {
                        if (!stack.isEmpty())
                            stack.removeLast();
                    } else {
                        stack.append(tag);
                    }
                }
                if (!stack.isEmpty()) {
                    openTag = stack.last();
                    for (qsizetype s = 0; s < stack.size(); ++s)
                        line += QLatin1StringView("</font>");
                } else {
                    openTag.clear();
                }
            }
            return parts;
        }

    } // namespace

    void appendEscapedQuickLookHtml(QString& out, QStringView text) {
        qsizetype flushFrom = 0;
        for (qsizetype i = 0; i < text.size(); ++i) {
            const QChar c = text.at(i);
            if (c != QLatin1Char('&') && c != QLatin1Char('<') && c != QLatin1Char('>'))
                continue;
            if (i > flushFrom)
                out += text.sliced(flushFrom, i - flushFrom);
            if (c == QLatin1Char('&'))
                out += QLatin1StringView("&amp;");
            else if (c == QLatin1Char('<'))
                out += QLatin1StringView("&lt;");
            else
                out += QLatin1StringView("&gt;");
            flushFrom = i + 1;
        }
        if (flushFrom < text.size())
            out += text.sliced(flushFrom);
    }

    QString escapeQuickLookHtml(QStringView text) {
        QString out;
        out.reserve(text.size() + text.size() / 8);
        appendEscapedQuickLookHtml(out, text);
        return out;
    }

    QString formatQuickLookCodeHtml(const QString& text, const QString& language, bool showLineNumbers, bool lowPower, const QVariantMap& colors) {
        QString source = text;
        source.replace(QLatin1StringView("\r\n"), QLatin1StringView("\n"));
        const QStringList rawLines         = source.split(QLatin1Char('\n'));
        const bool        truncatedByLines = rawLines.size() > kMaxCodeLines;
        if (truncatedByLines)
            source = rawLines.mid(0, kMaxCodeLines).join(QLatin1Char('\n'));

        const QString highlighted =
            (source.size() > kMaxHighlightSize || lowPower) ? escapeQuickLookHtml(source) : highlightCode(source, language.isEmpty() ? QStringLiteral("text") : language, colors);

        const QStringList lines    = splitHighlightedLines(highlighted);
        const QString     cMuted   = colors.value(QStringLiteral("textMuted"), colors.value(QStringLiteral("muted"), QStringLiteral("#888888"))).toString();
        const QString     cMain    = colors.value(QStringLiteral("textMain"), QStringLiteral("#e6e1e5")).toString();
        const QString     monoFont = escapeQuickLookHtml(colors.value(QStringLiteral("monoFont"), QStringLiteral("monospace")).toString());

        QStringList       gutter;
        QStringList       codeLines;
        gutter.reserve(lines.size() + 1);
        codeLines.reserve(lines.size() + 1);
        for (qsizetype i = 0; i < lines.size(); ++i) {
            QString   line   = lines.at(i);
            qsizetype spaces = 0;
            while (spaces < line.size() && line.at(spaces) == QLatin1Char(' '))
                ++spaces;
            if (spaces > 0)
                line = QStringLiteral("&nbsp;").repeated(spaces) + line.sliced(spaces);
            if (line.isEmpty())
                line = QStringLiteral("&nbsp;");
            gutter.append(QString::number(i + 1));
            codeLines.append(std::move(line));
        }
        if (truncatedByLines) {
            gutter.append(QStringLiteral("..."));
            codeLines.append(QStringLiteral("<font color=\"%1\">preview truncated</font>").arg(cMuted));
        }

        if (!showLineNumbers)
            return QStringLiteral("<pre style=\"margin:0; font-family:'%1';\">%2</pre>").arg(monoFont, codeLines.join(QLatin1StringView("<br>")));

        return QStringLiteral("<table cellpadding=\"0\" cellspacing=\"0\"><tr>"
                              "<td valign=\"top\" align=\"right\" style=\"padding-right:12px;\">"
                              "<font color=\"%1\" face=\"%2\">%3</font></td>"
                              "<td valign=\"top\"><font color=\"%4\" face=\"%2\">%5</font></td>"
                              "</tr></table>")
            .arg(cMuted, monoFont, gutter.join(QLatin1StringView("<br>")), cMain, codeLines.join(QLatin1StringView("<br>")));
    }

} // namespace loaf
