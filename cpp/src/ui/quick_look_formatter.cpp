#include "quick_look_formatter.hpp"

#include "qregularexpression.h"

#include <algorithm>
#include <string>
#include <string_view>
#include <unordered_set>

namespace loaf {

    namespace {

        QString escapeHtml(const QString& text) {
            QString out;
            out.reserve(text.size() + text.size() / 8);
            for (const QChar c : text) {
                if (c == QLatin1Char('&'))
                    out += QLatin1StringView("&amp;");
                else if (c == QLatin1Char('<'))
                    out += QLatin1StringView("&lt;");
                else if (c == QLatin1Char('>'))
                    out += QLatin1StringView("&gt;");
                else
                    out += c;
            }
            return out;
        }

        QString colorSpan(const QString& color, const QString& text, bool bold = false) {
            if (bold)
                return QStringLiteral("<font color=\"%1\" weight=\"bold\">%2</font>").arg(color, escapeHtml(text));
            return QStringLiteral("<font color=\"%1\">%2</font>").arg(color, escapeHtml(text));
        }

        std::unordered_set<std::string_view> keywordsForLanguage(std::string_view language) {
            static constexpr std::string_view kCommon =
                "if else for while return function class const let var new this null true false import from export default switch case break continue do try catch finally throw "
                "async await typeof instanceof extends super static public private protected interface enum implements package void int float double char bool string";
            std::string_view src = kCommon;
            if (language == "rust") {
                src = "fn let mut const static struct enum impl trait pub use mod match if else for while loop return where ref self Self crate as in break continue unsafe move "
                      "dyn box async await Some None Ok Err";
            } else if (language == "python") {
                src = "def class return if elif else for while import from as with try except finally raise lambda None True False and or not in is pass yield async await global "
                      "nonlocal assert del";
            } else if (language == "c" || language == "cpp") {
                src = "if else for while return function class const let var new this null true false import from export default switch case break continue do try catch finally "
                      "throw static public private protected enum void int float double char bool size_t typedef struct union namespace template typename operator using virtual "
                      "override delete nullptr sizeof auto constexpr noexcept";
            } else if (language == "java") {
                src = "if else for while return class const new this null true false import switch case break continue do try catch finally throw static public private protected "
                      "interface enum implements package void int long double float boolean char byte short abstract extends throws synchronized native final transient";
            } else if (language == "go") {
                src = "package import func var const type struct interface map chan go defer if else for range return switch case break continue select fallthrough nil true "
                      "false";
            } else if (language == "shell" || language == "nix") {
                src = "if then else elif fi for while do done case esac function return export local readonly source echo cd exit set unset in with let rec inherit";
            } else if (language == "lua") {
                src = "function local end if then elseif else for while do return break repeat until nil true false and or not in";
            } else if (language == "sql") {
                src = "select from where insert into values update set delete create table drop alter index join inner left right outer on group by order having limit offset "
                      "union distinct as and or not null primary key foreign references default";
            } else if (language == "css") {
                src = "important media supports keyframes import charset font-face root inherit initial unset";
            }

            std::unordered_set<std::string_view> set;
            std::size_t                          pos = 0;
            while (pos < src.size()) {
                const std::size_t next = src.find(' ', pos);
                const auto        tok  = (next == std::string_view::npos) ? src.substr(pos) : src.substr(pos, next - pos);
                if (!tok.empty())
                    set.insert(tok);
                if (next == std::string_view::npos)
                    break;
                pos = next + 1;
            }
            return set;
        }

        QString highlightCode(const QString& code, const QString& language, const QVariantMap& colors) {
            const std::string               langStr  = language.toStdString();
            const auto                      keywords = keywordsForLanguage(langStr);
            const QString                   cComment = colors.value(QStringLiteral("comment"), QStringLiteral("#888888")).toString();
            const QString                   cString  = colors.value(QStringLiteral("string"), QStringLiteral("#98c379")).toString();
            const QString                   cNumber  = colors.value(QStringLiteral("number"), QStringLiteral("#d19a66")).toString();
            const QString                   cKeyword = colors.value(QStringLiteral("keyword"), QStringLiteral("#c678dd")).toString();

            const bool                      hashOnly = (langStr == "python" || langStr == "shell" || langStr == "nix" || langStr == "yaml");
            static const QRegularExpression kHashRe(
                QStringLiteral("(^#!.*|//[^\\n]*|#[^\\n]*)|(\"(?:\\\\.|[^\"\\\\\\n])*\"|'(?:\\\\.|[^'\\\\\\n])*')|(\\b\\d+(?:\\.\\d+)?\\b)|([A-Za-z_][A-Za-z0-9_]*)"),
                QRegularExpression::MultilineOption);
            static const QRegularExpression kCStyleRe(QStringLiteral("(/\\*[\\s\\S]*?\\*/|//"
                                                                     "[^\\n]*|<!--[\\s\\S]*?-->|#[^\\n]*)|(\"(?:\\\\.|[^\"\\\\\\n])*\"|'(?:\\\\.|[^'\\\\\\n])*'|`(?:\\\\.|[^`\\\\])"
                                                                     "*`)|(\\b\\d+(?:\\.\\d+)?\\b)|([A-Za-z_][A-Za-z0-9_]*)"),
                                                      QRegularExpression::MultilineOption);

            const QRegularExpression&       re = hashOnly ? kHashRe : kCStyleRe;
            QString                         out;
            out.reserve(code.size() * 2);
            qsizetype last = 0;
            auto      it   = re.globalMatch(code);
            while (it.hasNext()) {
                const QRegularExpressionMatch m = it.next();
                if (m.capturedStart() > last)
                    out += escapeHtml(code.mid(last, m.capturedStart() - last));
                if (!m.captured(1).isEmpty()) {
                    out += colorSpan(cComment, m.captured(1));
                } else if (!m.captured(2).isEmpty()) {
                    out += colorSpan(cString, m.captured(2));
                } else if (!m.captured(3).isEmpty()) {
                    out += colorSpan(cNumber, m.captured(3));
                } else if (!m.captured(4).isEmpty()) {
                    const QString     tok    = m.captured(4);
                    const std::string tokStd = tok.toStdString();
                    if (keywords.contains(tokStd))
                        out += colorSpan(cKeyword, tok, true);
                    else
                        out += escapeHtml(tok);
                }
                last = m.capturedEnd();
            }
            if (last < code.size())
                out += escapeHtml(code.mid(last));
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

            const QStringList               lines  = src.split(QLatin1Char('\n'));
            bool                            inCode = false;
            QString                         html;
            html.reserve(src.size() * 2);

            for (const QString& line : lines) {
                const QString trimmed = line.trimmed();
                if (trimmed.startsWith(QLatin1StringView("```"))) {
                    inCode = !inCode;
                    html += colorSpan(outline, trimmed) + QLatin1StringView("<br>");
                    continue;
                }
                if (inCode) {
                    html += colorSpan(codeFg, line) + QLatin1StringView("<br>");
                    continue;
                }
                if (trimmed.isEmpty()) {
                    html += QLatin1StringView("<br>");
                    continue;
                }
                if (const auto hm = kHeadingRe.match(trimmed); hm.hasMatch()) {
                    const int level = static_cast<int>(hm.captured(1).size());
                    html += QStringLiteral("<font color=\"%1\" weight=\"bold\" size=\"%2\">%3</font><br>")
                                .arg(primary)
                                .arg(20 - level * 2)
                                .arg(renderMarkdownInline(escapeHtml(hm.captured(2)), primary));
                    continue;
                }
                if (kRuleRe.match(trimmed).hasMatch()) {
                    html += colorSpan(outline, QStringLiteral("──────────")) + QLatin1StringView("<br>");
                    continue;
                }
                if (kQuoteRe.match(trimmed).hasMatch()) {
                    QString body = trimmed;
                    body.remove(kQuoteRe);
                    html += QStringLiteral("<font color=\"%1\">│ %2</font><br>").arg(textMuted, renderMarkdownInline(escapeHtml(body), primary));
                    continue;
                }
                if (const auto bm = kBulletRe.match(line); bm.hasMatch()) {
                    const qsizetype indent = std::min<qsizetype>(bm.captured(1).size(), 8);
                    const QString   pad    = QStringLiteral("&nbsp;").repeated(indent);
                    const QString   mark   = bm.captured(2);
                    const QString   marker = (!mark.isEmpty() && mark.at(0).isDigit()) ? (mark + QLatin1Char(' ')) : QStringLiteral("• ");
                    html += pad + colorSpan(primary, marker) + renderMarkdownInline(escapeHtml(bm.captured(3)), primary) + QLatin1StringView("<br>");
                    continue;
                }
                html += renderMarkdownInline(escapeHtml(line), primary) + QLatin1StringView("<br>");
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
