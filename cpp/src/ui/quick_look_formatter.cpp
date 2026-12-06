#include "quick_look_formatter.hpp"

#include "qregularexpression.h"
#include "qstringtokenizer.h"

#include <algorithm>
#include <array>
#include <span>
#include <string_view>

namespace loaf {

    namespace {

        void appendEscapedHtml(QString& out, QStringView text) {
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

        QString escapeHtml(QStringView text) {
            QString out;
            out.reserve(text.size() + text.size() / 8);
            appendEscapedHtml(out, text);
            return out;
        }

        void appendColorSpan(QString& out, QStringView color, QStringView text, bool bold = false) {
            out += QLatin1StringView("<font color=\"");
            out += color;
            if (bold)
                out += QLatin1StringView("\" weight=\"bold\">");
            else
                out += QLatin1StringView("\">");
            appendEscapedHtml(out, text);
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
                                                            "interface", "enum", "implements", "package", "void", "int", "float", "double", "char", "bool", "string");

        constexpr auto kRustKeywords = makeSortedKeywords("fn", "let", "mut", "const", "static", "struct", "enum", "impl", "trait", "pub", "use", "mod", "match", "if", "else",
                                                          "for", "while", "loop", "return", "where", "ref", "self", "Self", "crate", "as", "in", "break", "continue", "unsafe",
                                                          "move", "dyn", "box", "async", "await", "Some", "None", "Ok", "Err");

        constexpr auto kPythonKeywords =
            makeSortedKeywords("def", "class", "return", "if", "elif", "else", "for", "while", "import", "from", "as", "with", "try", "except", "finally", "raise", "lambda",
                               "None", "True", "False", "and", "or", "not", "in", "is", "pass", "yield", "async", "await", "global", "nonlocal", "assert", "del");

        constexpr auto kCppKeywords =
            makeSortedKeywords("if", "else", "for", "while", "return", "function", "class", "const", "let", "var", "new", "this", "null", "true", "false", "import", "from",
                               "export", "default", "switch", "case", "break", "continue", "do", "try", "catch", "finally", "throw", "static", "public", "private", "protected",
                               "enum", "void", "int", "float", "double", "char", "bool", "size_t", "typedef", "struct", "union", "namespace", "template", "typename", "operator",
                               "using", "virtual", "override", "delete", "nullptr", "sizeof", "auto", "constexpr", "noexcept");

        constexpr auto kJavaKeywords =
            makeSortedKeywords("if", "else", "for", "while", "return", "class", "const", "new", "this", "null", "true", "false", "import", "switch", "case", "break", "continue",
                               "do", "try", "catch", "finally", "throw", "static", "public", "private", "protected", "interface", "enum", "implements", "package", "void", "int",
                               "long", "double", "float", "boolean", "char", "byte", "short", "abstract", "extends", "throws", "synchronized", "native", "final", "transient");

        constexpr auto kGoKeywords = makeSortedKeywords("package", "import", "func", "var", "const", "type", "struct", "interface", "map", "chan", "go", "defer", "if", "else",
                                                        "for", "range", "return", "switch", "case", "break", "continue", "select", "fallthrough", "nil", "true", "false");

        constexpr auto kShellKeywords = makeSortedKeywords("if", "then", "else", "elif", "fi", "for", "while", "do", "done", "case", "esac", "function", "return", "export",
                                                           "local", "readonly", "source", "echo", "cd", "exit", "set", "unset", "in", "with", "let", "rec", "inherit");

        constexpr auto kLuaKeywords = makeSortedKeywords("function", "local", "end", "if", "then", "elseif", "else", "for", "while", "do", "return", "break", "repeat", "until",
                                                         "nil", "true", "false", "and", "or", "not", "in");

        constexpr auto kSqlKeywords = makeSortedKeywords("select", "from", "where", "insert", "into", "values", "update", "set", "delete", "create", "table", "drop", "alter",
                                                         "index", "join", "inner", "left", "right", "outer", "on", "group", "by", "order", "having", "limit", "offset", "union",
                                                         "distinct", "as", "and", "or", "not", "null", "primary", "key", "foreign", "references", "default");

        constexpr auto kCssKeywords = makeSortedKeywords("important", "media", "supports", "keyframes", "import", "charset", "font-face", "root", "inherit", "initial", "unset");

        std::span<const std::string_view> keywordsForLanguage(QStringView language) {
            if (language == QLatin1StringView("rust"))
                return kRustKeywords;
            if (language == QLatin1StringView("python"))
                return kPythonKeywords;
            if (language == QLatin1StringView("c") || language == QLatin1StringView("cpp"))
                return kCppKeywords;
            if (language == QLatin1StringView("java"))
                return kJavaKeywords;
            if (language == QLatin1StringView("go"))
                return kGoKeywords;
            if (language == QLatin1StringView("shell") || language == QLatin1StringView("nix"))
                return kShellKeywords;
            if (language == QLatin1StringView("lua"))
                return kLuaKeywords;
            if (language == QLatin1StringView("sql"))
                return kSqlKeywords;
            if (language == QLatin1StringView("css"))
                return kCssKeywords;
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

        QString highlightCode(const QString& code, const QString& language, const QVariantMap& colors) {
            const auto                      keywords = keywordsForLanguage(language);
            const QString                   cComment = colors.value(QStringLiteral("comment"), QStringLiteral("#888888")).toString();
            const QString                   cString  = colors.value(QStringLiteral("string"), QStringLiteral("#98c379")).toString();
            const QString                   cNumber  = colors.value(QStringLiteral("number"), QStringLiteral("#d19a66")).toString();
            const QString                   cKeyword = colors.value(QStringLiteral("keyword"), QStringLiteral("#c678dd")).toString();

            const bool                      hashOnly = (language == QLatin1StringView("python") || language == QLatin1StringView("shell") || language == QLatin1StringView("nix") ||
                                   language == QLatin1StringView("yaml"));
            static const QRegularExpression kHashRe(
                QStringLiteral("(^#!.*|//[^\\n]*|#[^\\n]*)|(\"(?:\\\\.|[^\"\\\\\\n])*\"|'(?:\\\\.|[^'\\\\\\n])*')|(\\b\\d+(?:\\.\\d+)?\\b)|([A-Za-z_][A-Za-z0-9_]*)"),
                QRegularExpression::MultilineOption);
            static const QRegularExpression kCStyleRe(QStringLiteral("(/\\*[\\s\\S]*?\\*/|//"
                                                                     "[^\\n]*|<!--[\\s\\S]*?-->|#[^\\n]*)|(\"(?:\\\\.|[^\"\\\\\\n])*\"|'(?:\\\\.|[^'\\\\\\n])*'|`(?:\\\\.|[^`\\\\])"
                                                                     "*`)|(\\b\\d+(?:\\.\\d+)?\\b)|([A-Za-z_][A-Za-z0-9_]*)"),
                                                      QRegularExpression::MultilineOption);

            const QRegularExpression&       re = hashOnly ? kHashRe : kCStyleRe;
            const QStringView               codeView(code);
            QString                         out;
            out.reserve(code.size() * 2);
            qsizetype last = 0;
            auto      it   = re.globalMatchView(codeView);
            while (it.hasNext()) {
                const QRegularExpressionMatch m = it.next();
                if (m.capturedStart() > last)
                    appendEscapedHtml(out, codeView.sliced(last, m.capturedStart() - last));
                if (const QStringView comment = m.capturedView(1); !comment.isEmpty()) {
                    appendColorSpan(out, cComment, comment);
                } else if (const QStringView str = m.capturedView(2); !str.isEmpty()) {
                    appendColorSpan(out, cString, str);
                } else if (const QStringView num = m.capturedView(3); !num.isEmpty()) {
                    appendColorSpan(out, cNumber, num);
                } else if (const QStringView tok = m.capturedView(4); !tok.isEmpty()) {
                    if (isKeyword(keywords, tok))
                        appendColorSpan(out, cKeyword, tok, true);
                    else
                        appendEscapedHtml(out, tok);
                }
                last = m.capturedEnd();
            }
            if (last < codeView.size())
                appendEscapedHtml(out, codeView.sliced(last));
            return out;
        }

        QString renderMarkdownInline(const QString& escaped, const QString& primaryColor) {
            static const QRegularExpression kCodeRe(QStringLiteral("`([^`]+)`"));
            static const QRegularExpression kBoldRe(QStringLiteral("\\*\\*([^*]+)\\*\\*"));
            static const QRegularExpression kItalicRe(QStringLiteral("(^|[^*])\\*([^*\\n]+)\\*"));
            static const QRegularExpression kLinkRe(QStringLiteral("\\[([^\\]]+)\\]\\(([^)\\s]+)\\)"));

            QString                         out = escaped;
            out.replace(kCodeRe, QStringLiteral("<font color=\"%1\"><i>\\1</i></font>").arg(primaryColor));
            out.replace(kBoldRe, QStringLiteral("<b>\\1</b>"));
            out.replace(kItalicRe, QStringLiteral("\\1<i>\\2</i>"));
            out.replace(kLinkRe, QStringLiteral("<font color=\"%1\" underline=\"single\">\\1</font>").arg(primaryColor));
            return out;
        }

        QString renderMarkdown(const QString& src, const QVariantMap& colors) {
            const QString                   primary   = colors.value(QStringLiteral("primary"), QStringLiteral("#d0bcff")).toString();
            const QString                   outline   = colors.value(QStringLiteral("comment"), QStringLiteral("#888888")).toString();
            const QString                   codeFg    = colors.value(QStringLiteral("codeFg"), primary).toString();
            const QString                   textMuted = colors.value(QStringLiteral("muted"), outline).toString();

            static const QRegularExpression kHeadingRe(QStringLiteral("^(#{1,6})\\s+(.*)$"));
            static const QRegularExpression kRuleRe(QStringLiteral("^(-{3,}|\\*{3,}|_{3,})$"));
            static const QRegularExpression kQuoteRe(QStringLiteral("^>\\s?"));
            static const QRegularExpression kBulletRe(QStringLiteral("^(\\s*)([-*+]|\\d+[.)])\\s+(.*)$"));

            bool                            inCode = false;
            QString                         html;
            html.reserve(src.size() * 2);

            for (const QStringView line : QStringTokenizer{src, QLatin1Char('\n')}) {
                const QStringView trimmed = line.trimmed();
                if (trimmed.startsWith(QLatin1StringView("```"))) {
                    inCode = !inCode;
                    appendColorSpan(html, outline, trimmed);
                    html += QLatin1StringView("<br>");
                    continue;
                }
                if (inCode) {
                    appendColorSpan(html, codeFg, line);
                    html += QLatin1StringView("<br>");
                    continue;
                }
                if (trimmed.isEmpty()) {
                    html += QLatin1StringView("<br>");
                    continue;
                }
                if (const auto hm = kHeadingRe.matchView(trimmed); hm.hasMatch()) {
                    const int level = static_cast<int>(hm.capturedLength(1));
                    html += QStringLiteral("<font color=\"%1\" weight=\"bold\" size=\"%2\">%3</font><br>")
                                .arg(primary)
                                .arg(20 - level * 2)
                                .arg(renderMarkdownInline(escapeHtml(hm.capturedView(2)), primary));
                    continue;
                }
                if (kRuleRe.matchView(trimmed).hasMatch()) {
                    appendColorSpan(html, outline, QStringLiteral("──────────"));
                    html += QLatin1StringView("<br>");
                    continue;
                }
                if (const auto qm = kQuoteRe.matchView(trimmed); qm.hasMatch()) {
                    const QStringView body = trimmed.sliced(qm.capturedEnd());
                    html += QStringLiteral("<font color=\"%1\">│ %2</font><br>").arg(textMuted, renderMarkdownInline(escapeHtml(body), primary));
                    continue;
                }
                if (const auto bm = kBulletRe.matchView(line); bm.hasMatch()) {
                    const qsizetype indent = std::min<qsizetype>(bm.capturedLength(1), 8);
                    for (qsizetype i = 0; i < indent; ++i)
                        html += QLatin1StringView("&nbsp;");
                    const QStringView mark = bm.capturedView(2);
                    if (!mark.isEmpty() && mark.at(0).isDigit()) {
                        QString marker;
                        marker.reserve(mark.size() + 1);
                        marker += mark;
                        marker += QLatin1Char(' ');
                        appendColorSpan(html, primary, marker);
                    } else {
                        appendColorSpan(html, primary, QStringLiteral("• "));
                    }
                    html += renderMarkdownInline(escapeHtml(bm.capturedView(3)), primary);
                    html += QLatin1StringView("<br>");
                    continue;
                }
                html += renderMarkdownInline(escapeHtml(line), primary);
                html += QLatin1StringView("<br>");
            }
            return html;
        }

    } // namespace

    QString CQuickLookFormatter::formatHtml(const QString& text, const QString& kind, const QString& language, bool lowPower, const QVariantMap& colors) {
        if (kind != QLatin1StringView("text") && kind != QLatin1StringView("archive"))
            return {};
        if (language == QLatin1StringView("markdown"))
            return renderMarkdown(text, colors);
        if (kind == QLatin1StringView("archive"))
            return QStringLiteral("<pre style=\"margin:0px\">%1</pre>").arg(escapeHtml(text));
        const bool isCode = !language.isEmpty() && language != QLatin1StringView("text") && language != QLatin1StringView("markdown");
        if (!isCode)
            return escapeHtml(text);
        if (text.size() > 65536 || lowPower)
            return QStringLiteral("<pre style=\"margin:0px\">%1</pre>").arg(escapeHtml(text));
        return QStringLiteral("<pre style=\"margin:0px\">%1</pre>").arg(highlightCode(text, language, colors));
    }

} // namespace loaf
