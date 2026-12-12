#include "QuickLookMarkdown.hpp"

#include "QuickLookHighlighter.hpp"

#include "qregularexpression.h"
#include "qstringlist.h"
#include "qurl.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace loaf {

    namespace {

        struct SMarkdownPalette {
            QString primary;
            QString secondary;
            QString warning;
            QString danger;
            QString success;
            QString outline;
            QString separator;
            QString surfaceContainer;
            QString surfaceContainerHigh;
            QString textMain;
            QString textMuted;
            QString monoFont;
            double  fontScale = 1.0;
        };

        SMarkdownPalette paletteFromColors(const QVariantMap& colors) {
            SMarkdownPalette p;
            p.primary              = colors.value(QStringLiteral("primary"), QStringLiteral("#d0bcff")).toString();
            p.secondary            = colors.value(QStringLiteral("secondary"), colors.value(QStringLiteral("codeFg"), p.primary)).toString();
            p.warning              = colors.value(QStringLiteral("warning"), QStringLiteral("#f0c36d")).toString();
            p.danger               = colors.value(QStringLiteral("danger"), QStringLiteral("#e8a191")).toString();
            p.success              = colors.value(QStringLiteral("success"), QStringLiteral("#7dd89b")).toString();
            p.outline              = colors.value(QStringLiteral("outline"), colors.value(QStringLiteral("comment"), QStringLiteral("#888888"))).toString();
            p.separator            = colors.value(QStringLiteral("separator"), p.outline).toString();
            p.surfaceContainer     = colors.value(QStringLiteral("surfaceContainer"), QStringLiteral("#18181c")).toString();
            p.surfaceContainerHigh = colors.value(QStringLiteral("surfaceContainerHigh"), QStringLiteral("#222228")).toString();
            p.textMain             = colors.value(QStringLiteral("textMain"), QStringLiteral("#e6e1e5")).toString();
            p.textMuted            = colors.value(QStringLiteral("textMuted"), colors.value(QStringLiteral("muted"), p.outline)).toString();
            p.monoFont             = escapeQuickLookHtml(colors.value(QStringLiteral("monoFont"), QStringLiteral("monospace")).toString());
            const double fs        = colors.value(QStringLiteral("fontScale"), 1.0).toDouble();
            p.fontScale            = (std::isfinite(fs) && fs > 0.5 && fs < 3.0) ? fs : 1.0;
            return p;
        }

        int scaledFontSize(const SMarkdownPalette& p, int basePx) {
            return std::max(8, static_cast<int>(std::lround(static_cast<double>(basePx) * p.fontScale)));
        }

        int headingSize(const SMarkdownPalette& p, int level) {
            static constexpr std::array<int, 6> kSizes = {24, 20, 17, 15, 14, 13};
            const std::size_t                   idx    = static_cast<std::size_t>(std::clamp(level, 1, 6) - 1);
            return scaledFontSize(p, kSizes[idx]);
        }

        QString stripQuotes(const QString& raw) {
            QString s = raw.trimmed();
            if (s.size() >= 2 && ((s.startsWith(QLatin1Char('"')) && s.endsWith(QLatin1Char('"'))) || (s.startsWith(QLatin1Char('\'')) && s.endsWith(QLatin1Char('\'')))))
                return s.sliced(1, s.size() - 2);
            return s;
        }

        QVariantList parseFrontmatterLines(const QStringList& lines, qsizetype from, qsizetype to) {
            static const QRegularExpression kPropRe(QStringLiteral(R"(^([A-Za-z0-9_\- ]+):\s*(.*)$)"));
            static const QRegularExpression kListItemRe(QStringLiteral(R"(^\s*-\s+(.*)$)"));
            static const QRegularExpression kBoolRe(QStringLiteral(R"(^(true|false)$)"), QRegularExpression::CaseInsensitiveOption);
            static const QRegularExpression kDateRe(QStringLiteral(R"(^\d{4}-\d{2}-\d{2})"));

            struct SProp {
                QString     key;
                QString     value;
                QStringList values;
                QString     kind = QStringLiteral("text");
            };
            std::vector<SProp> props;

            for (qsizetype i = from; i <= to; ++i) {
                const QString& line = lines.at(i);
                if (const auto m = kPropRe.match(line); m.hasMatch()) {
                    SProp prop;
                    prop.key       = m.captured(1).trimmed();
                    QString val    = m.captured(2).trimmed();
                    bool    isList = false;
                    if (val.startsWith(QLatin1Char('[')) && val.endsWith(QLatin1Char(']'))) {
                        const QStringList parts = val.sliced(1, val.size() - 2).split(QLatin1Char(','));
                        for (const QString& part : parts) {
                            const QString item = stripQuotes(part);
                            if (!item.isEmpty())
                                prop.values.append(item);
                        }
                        isList = prop.values.size() > 1;
                        val    = prop.values.join(QLatin1StringView(", "));
                    } else if (!val.isEmpty()) {
                        val = stripQuotes(val);
                    }
                    prop.value = val;
                    if (kBoolRe.match(val).hasMatch())
                        prop.kind = QStringLiteral("checkbox");
                    if (kDateRe.match(val).hasMatch())
                        prop.kind = QStringLiteral("date");
                    if (isList || prop.values.size() > 1)
                        prop.kind = QStringLiteral("list");
                    props.push_back(std::move(prop));
                    continue;
                }
                if (const auto li = kListItemRe.match(line); li.hasMatch() && !props.empty()) {
                    const QString item = stripQuotes(li.captured(1));
                    if (!item.isEmpty()) {
                        SProp& current = props.back();
                        current.values.append(item);
                        current.value = current.values.join(QLatin1StringView(", "));
                        if (current.values.size() > 1)
                            current.kind = QStringLiteral("list");
                    }
                }
            }

            QVariantList out;
            out.reserve(static_cast<qsizetype>(props.size()));
            for (SProp& prop : props) {
                if (!prop.values.isEmpty() && prop.kind != QLatin1StringView("checkbox") && prop.kind != QLatin1StringView("date"))
                    prop.kind = prop.values.size() > 1 ? QStringLiteral("list") : QStringLiteral("pill");
                if (prop.values.isEmpty() && !prop.value.isEmpty() && kBoolRe.match(prop.value).hasMatch())
                    prop.kind = QStringLiteral("checkbox");
                if (prop.values.isEmpty() && kDateRe.match(prop.value).hasMatch())
                    prop.kind = QStringLiteral("date");
                out.append(QVariantMap{
                    {QStringLiteral("key"), prop.key},
                    {QStringLiteral("value"), prop.value},
                    {QStringLiteral("values"), QVariant(prop.values)},
                    {QStringLiteral("kind"), prop.kind},
                });
            }
            return out;
        }

        QString escapeForMd(const QString& text) {
            static const QRegularExpression kAmpRe(QStringLiteral(R"(&(?!(?:amp|lt|gt|quot|nbsp|#\d+|#x[0-9a-fA-F]+);))"));
            static const QRegularExpression kLtRe(QStringLiteral(R"(<(?!/?[A-Za-z][A-Za-z0-9-]*(?:\s[^>]*)?/?>))"));
            QString                         out = text;
            out.replace(kAmpRe, QStringLiteral("&amp;"));
            out.replace(kLtRe, QStringLiteral("&lt;"));
            return out;
        }

        template <typename Fn>
        QString replaceMatches(const QString& input, const QRegularExpression& re, Fn&& builder) {
            QString out;
            out.reserve(input.size() + 32);
            qsizetype last = 0;
            auto      it   = re.globalMatch(input);
            while (it.hasNext()) {
                const QRegularExpressionMatch m = it.next();
                out += QStringView(input).sliced(last, m.capturedStart() - last);
                out += builder(m);
                last = m.capturedEnd();
            }
            out += QStringView(input).sliced(last);
            return out;
        }

        QString renderMdInline(const QString& text, const SMarkdownPalette& p) {
            static const QRegularExpression kEmbedRe(QStringLiteral(R"(!\[\[([^\]|#]+)(#[^\]|]+)?(?:\|([^\]]+))?\]\])"));
            static const QRegularExpression kWikiRe(QStringLiteral(R"(\[\[([^\]|#]+)(#[^\]|]+)?(?:\|([^\]]+))?\]\])"));
            static const QRegularExpression kCodeRe(QStringLiteral(R"(`([^`\n]+)`)"));
            static const QRegularExpression kImgRe(QStringLiteral(R"(!\[([^\]]*)\]\(([^)\s]+)\))"));
            static const QRegularExpression kLinkRe(QStringLiteral(R"(\[([^\]]+)\]\(([^)\s]+)\))"));
            static const QRegularExpression kBoldStarRe(QStringLiteral(R"(\*\*([^*\n]+)\*\*)"));
            static const QRegularExpression kBoldUnderRe(QStringLiteral(R"(__([^_\n]+)__)"));
            static const QRegularExpression kStrikeRe(QStringLiteral(R"(~~([^~\n]+)~~)"));
            static const QRegularExpression kMarkRe(QStringLiteral(R"(==([^=\n]+)==)"));
            static const QRegularExpression kItalicStarRe(QStringLiteral(R"((^|[^*])\*([^*\n]+)\*(?!\*))"));
            static const QRegularExpression kItalicUnderRe(QStringLiteral(R"((^|[^_])_([^_\n]+)_(?!_))"));
            static const QRegularExpression kTagRe(QStringLiteral(R"((^|[\s(])#([A-Za-z0-9_\-/]+))"));

            QString                         out = escapeForMd(text);
            out                                 = replaceMatches(out, kEmbedRe, [&](const QRegularExpressionMatch& m) {
                const QString name = !m.captured(3).isEmpty() ? m.captured(3) : (m.captured(1) + m.captured(2));
                return QStringLiteral("<font color=\"%1\">%2</font>").arg(p.primary, escapeQuickLookHtml(name));
            });
            out                                 = replaceMatches(out, kWikiRe, [&](const QRegularExpressionMatch& m) {
                const QString name   = !m.captured(3).isEmpty() ? m.captured(3) : (m.captured(1) + m.captured(2));
                const QString target = QString::fromUtf8(QUrl::toPercentEncoding(m.captured(1)));
                const QString anchor = m.captured(2).isEmpty() ? QString{} : QString::fromUtf8(QUrl::toPercentEncoding(m.captured(2)));
                return QStringLiteral("<a href=\"obsidian://%1%2\" style=\"color:%3; text-decoration:underline;\">%4</a>")
                    .arg(target, anchor, p.primary, escapeQuickLookHtml(name));
            });
            out                                 = replaceMatches(out, kCodeRe, [&](const QRegularExpressionMatch& m) {
                return QStringLiteral("<font face=\"%1\" color=\"%2\">%3</font>").arg(p.monoFont, p.primary, escapeQuickLookHtml(m.captured(1)));
            });
            out                                 = replaceMatches(out, kImgRe, [&](const QRegularExpressionMatch& m) {
                const QString alt = m.captured(1).isEmpty() ? QStringLiteral("image") : m.captured(1);
                return QStringLiteral("<font color=\"%1\">[%2]</font>").arg(p.textMuted, escapeQuickLookHtml(alt));
            });
            out                                 = replaceMatches(out, kLinkRe, [&](const QRegularExpressionMatch& m) {
                return QStringLiteral("<a href=\"%1\" style=\"color:%2; text-decoration:underline;\">%3</a>")
                    .arg(escapeQuickLookHtml(m.captured(2)), p.primary, escapeForMd(m.captured(1)));
            });
            out.replace(kBoldStarRe, QStringLiteral("<b>\\1</b>"));
            out.replace(kBoldUnderRe, QStringLiteral("<b>\\1</b>"));
            out.replace(kStrikeRe, QStringLiteral("<s>\\1</s>"));
            out.replace(kMarkRe, QStringLiteral("<font color=\"%1\"><u>\\1</u></font>").arg(p.primary));
            out.replace(kItalicStarRe, QStringLiteral("\\1<i>\\2</i>"));
            out.replace(kItalicUnderRe, QStringLiteral("\\1<i>\\2</i>"));
            out.replace(kTagRe, QStringLiteral("\\1<font color=\"%1\">#\\2</font>").arg(p.secondary));
            return out;
        }

        QStringList tableCells(const QString& line) {
            QString trimmed = line.trimmed();
            if (trimmed.startsWith(QLatin1Char('|')))
                trimmed.remove(0, 1);
            if (trimmed.endsWith(QLatin1Char('|')))
                trimmed.chop(1);
            QStringList cells = trimmed.split(QLatin1Char('|'));
            for (QString& c : cells)
                c = c.trimmed();
            return cells;
        }

        bool isTableSep(const QString& line) {
            static const QRegularExpression kSepCellRe(QStringLiteral(R"(^:?-+:?$)"));
            const QString                   trimmed = line.trimmed();
            if (!trimmed.contains(QLatin1Char('|')) || !trimmed.contains(QLatin1Char('-')))
                return false;
            const QStringList cells = tableCells(trimmed);
            if (cells.isEmpty())
                return false;
            return std::ranges::all_of(cells, [](const QString& c) { return kSepCellRe.match(c).hasMatch(); });
        }

        QString calloutColor(const QString& kind, const SMarkdownPalette& p) {
            if (kind == QLatin1StringView("warning") || kind == QLatin1StringView("caution") || kind == QLatin1StringView("attention"))
                return p.warning;
            if (kind == QLatin1StringView("danger") || kind == QLatin1StringView("error") || kind == QLatin1StringView("bug") || kind == QLatin1StringView("failure"))
                return p.danger;
            if (kind == QLatin1StringView("success") || kind == QLatin1StringView("tip") || kind == QLatin1StringView("done") || kind == QLatin1StringView("check"))
                return p.success;
            if (kind == QLatin1StringView("example") || kind == QLatin1StringView("question") || kind == QLatin1StringView("quote"))
                return p.secondary;
            return p.primary;
        }

    } // namespace

    SQuickLookMarkdownResult renderQuickLookMarkdown(const QString& src, const QVariantMap& colors) {
        static const QRegularExpression kObsidianCommentRe(QStringLiteral(R"(%%[\s\S]*?%%)"));
        static const QRegularExpression kFenceRe(QStringLiteral(R"(^(```|~~~)\s*(.*)$)"));
        static const QRegularExpression kHeadingRe(QStringLiteral(R"(^(#{1,6})\s+(.*)$)"));
        static const QRegularExpression kTrailingHashesRe(QStringLiteral(R"(\s+#+\s*$)"));
        static const QRegularExpression kRuleRe(QStringLiteral(R"(^(-{3,}|\*{3,}|_{3,})$)"));
        static const QRegularExpression kQuoteRe(QStringLiteral(R"(^>\s?(.*)$)"));
        static const QRegularExpression kCalloutRe(QStringLiteral(R"(^\[!([A-Za-z]+)\]([+-]?)\s*(.*)$)"));
        static const QRegularExpression kTaskRe(QStringLiteral(R"(^(\s*)[-*+]\s+\[([ xX])\]\s+(.*)$)"));
        static const QRegularExpression kBulletRe(QStringLiteral(R"(^(\s*)[-*+]\s+(.*)$)"));
        static const QRegularExpression kOrderedRe(QStringLiteral(R"(^(\s*)\d+[.)]\s+(.*)$)"));

        const SMarkdownPalette          p    = paletteFromColors(colors);
        QString                         text = src;
        text.replace(QLatin1StringView("\r\n"), QLatin1StringView("\n"));
        text.remove(kObsidianCommentRe);

        QStringList              lines = text.split(QLatin1Char('\n'));
        SQuickLookMarkdownResult result;
        qsizetype                startLine = 0;

        if (!lines.isEmpty() && lines.first().trimmed() == QLatin1StringView("---")) {
            for (qsizetype fi = 1; fi < lines.size(); ++fi) {
                if (lines.at(fi).trimmed() == QLatin1StringView("---")) {
                    result.properties = parseFrontmatterLines(lines, 1, fi - 1);
                    startLine         = fi + 1;
                    break;
                }
            }
        }

        QString html;
        html.reserve(text.size() * 2);
        bool        inCode = false;
        QString     codeLang;
        QStringList codeLines;
        QString     listType;

        auto        closeList = [&]() {
            if (listType.isEmpty())
                return;
            html += (listType == QLatin1StringView("ol")) ? QLatin1StringView("</ol>") : QLatin1StringView("</ul>");
            listType.clear();
        };

        auto openList = [&](const QString& type) {
            if (listType == type)
                return;
            closeList();
            listType = type;
            html += (type == QLatin1StringView("ol")) ? QLatin1StringView("<ol style=\"margin-top:4px; margin-bottom:4px;\">") :
                                                        QLatin1StringView("<ul style=\"margin-top:4px; margin-bottom:4px;\">");
        };

        auto flushCode = [&]() {
            QStringList rendered;
            rendered.reserve(codeLines.size());
            for (const QString& clRaw : codeLines) {
                QString   cl     = escapeQuickLookHtml(clRaw);
                qsizetype spaces = 0;
                while (spaces < cl.size() && cl.at(spaces) == QLatin1Char(' '))
                    ++spaces;
                if (spaces > 0)
                    cl = QStringLiteral("&nbsp;").repeated(spaces) + cl.sliced(spaces);
                rendered.append(std::move(cl));
            }
            const QString langLabel = codeLang.isEmpty() ?
                QString{} :
                QStringLiteral("<tr><td bgcolor=\"%1\" cellpadding=\"6\"><font color=\"%2\" size=\"%3\" face=\"%4\">%5</font></td></tr>")
                    .arg(p.surfaceContainerHigh, p.textMuted, QString::number(scaledFontSize(p, 10)), p.monoFont, escapeQuickLookHtml(codeLang));
            html += QStringLiteral("<table width=\"100%\" cellpadding=\"0\" cellspacing=\"0\" style=\"margin-top:6px; margin-bottom:8px;\">%1"
                                   "<tr><td bgcolor=\"%2\"><table width=\"100%\" cellpadding=\"10\" cellspacing=\"0\"><tr><td>"
                                   "<font face=\"%3\" color=\"%4\" size=\"%5\">%6</font></td></tr></table></td></tr></table>")
                        .arg(langLabel, p.surfaceContainer, p.monoFont, p.textMain, QString::number(scaledFontSize(p, 12)), rendered.join(QLatin1StringView("<br>")));
            codeLines.clear();
            codeLang.clear();
        };

        for (qsizetype i = startLine; i < lines.size(); ++i) {
            const QString& line    = lines.at(i);
            const QString  trimmed = line.trimmed();

            if (const auto fm = kFenceRe.match(trimmed); fm.hasMatch()) {
                if (inCode) {
                    inCode = false;
                    flushCode();
                } else {
                    closeList();
                    inCode   = true;
                    codeLang = fm.captured(2).trimmed();
                    codeLines.clear();
                }
                continue;
            }
            if (inCode) {
                codeLines.append(line);
                continue;
            }

            if (trimmed.contains(QLatin1Char('|')) && i + 1 < lines.size() && isTableSep(lines.at(i + 1))) {
                closeList();
                const QStringList headers = tableCells(line);
                i += 2;
                html += QLatin1StringView("<table cellpadding=\"5\" cellspacing=\"0\" border=\"1\" style=\"margin-top:6px; margin-bottom:6px;\"><tr>");
                for (const QString& h : headers)
                    html += QStringLiteral("<th align=\"left\"><font color=\"%1\"><b>%2</b></font></th>").arg(p.textMuted, renderMdInline(h, p));
                html += QLatin1StringView("</tr>");
                while (i < lines.size() && lines.at(i).trimmed().contains(QLatin1Char('|')) && !isTableSep(lines.at(i))) {
                    const QStringList row = tableCells(lines.at(i));
                    html += QLatin1StringView("<tr>");
                    for (qsizetype c = 0; c < headers.size(); ++c) {
                        const QString cell = c < row.size() ? row.at(c) : QString{};
                        html += QStringLiteral("<td valign=\"top\"><font color=\"%1\">%2</font></td>").arg(p.textMain, renderMdInline(cell, p));
                    }
                    html += QLatin1StringView("</tr>");
                    ++i;
                }
                --i;
                html += QLatin1StringView("</table>");
                continue;
            }

            if (trimmed.isEmpty()) {
                closeList();
                html += QLatin1StringView("<div style=\"margin-top:6px;\"></div>");
                continue;
            }

            if (const auto hm = kHeadingRe.match(trimmed); hm.hasMatch()) {
                closeList();
                const int level = static_cast<int>(hm.capturedLength(1));
                QString   title = hm.captured(2);
                title.remove(kTrailingHashesRe);
                html += QStringLiteral("<div style=\"margin-top:%1px; margin-bottom:4px;\"><font color=\"%2\" size=\"%3\"><b>%4</b></font></div>")
                            .arg(level <= 2 ? 10 : 6)
                            .arg(p.primary)
                            .arg(headingSize(p, level))
                            .arg(renderMdInline(title, p));
                continue;
            }

            if (kRuleRe.match(trimmed).hasMatch()) {
                closeList();
                html += QStringLiteral("<table width=\"100%\" cellpadding=\"0\" cellspacing=\"0\" style=\"margin-top:10px; margin-bottom:10px;\">"
                                       "<tr><td bgcolor=\"%1\" height=\"1\"><font size=\"1\">&nbsp;</font></td></tr></table>")
                            .arg(p.separator);
                continue;
            }

            if (const auto qm = kQuoteRe.match(line); qm.hasMatch()) {
                closeList();
                const QString qtext = qm.captured(1);
                if (const auto cm = kCalloutRe.match(qtext.trimmed()); cm.hasMatch()) {
                    const QString kind  = cm.captured(1).toLower();
                    QString       title = cm.captured(3);
                    if (title.isEmpty() && !kind.isEmpty())
                        title = kind.at(0).toUpper() + kind.sliced(1);
                    const QString cColor = calloutColor(kind, p);
                    html += QStringLiteral("<table width=\"100%\" cellpadding=\"8\" cellspacing=\"0\" style=\"margin-top:6px; margin-bottom:6px;\"><tr>"
                                           "<td width=\"4\" bgcolor=\"%1\"></td><td bgcolor=\"%2\"><font color=\"%1\"><b>%3</b></font>")
                                .arg(cColor, p.surfaceContainer, escapeQuickLookHtml(title));
                    while (i + 1 < lines.size()) {
                        const auto nextMatch = kQuoteRe.match(lines.at(i + 1));
                        if (!nextMatch.hasMatch())
                            break;
                        ++i;
                        const QString nextQ = nextMatch.captured(1);
                        if (nextQ.trimmed().isEmpty())
                            html += QLatin1StringView("<div style=\"margin-top:4px;\"></div>");
                        else
                            html += QStringLiteral("<div><font color=\"%1\">%2</font></div>").arg(p.textMain, renderMdInline(nextQ, p));
                    }
                    html += QLatin1StringView("</td></tr></table>");
                    continue;
                }
                QString quoteBody;
                auto    appendQuoteLine = [&](const QString& ql) {
                    if (ql.trimmed().isEmpty())
                        quoteBody += QLatin1StringView("<div style=\"margin-top:4px;\"></div>");
                    else
                        quoteBody += QStringLiteral("<div><font color=\"%1\">%2</font></div>").arg(p.textMuted, renderMdInline(ql, p));
                };
                appendQuoteLine(qtext);
                while (i + 1 < lines.size()) {
                    const auto nextMatch = kQuoteRe.match(lines.at(i + 1));
                    if (!nextMatch.hasMatch())
                        break;
                    ++i;
                    appendQuoteLine(nextMatch.captured(1));
                }
                html += QStringLiteral("<table width=\"100%\" cellpadding=\"6\" cellspacing=\"0\" style=\"margin-top:4px; margin-bottom:4px;\"><tr>"
                                       "<td width=\"3\" bgcolor=\"%1\"></td><td>%2</td></tr></table>")
                            .arg(p.outline, quoteBody);
                continue;
            }

            if (const auto tm = kTaskRe.match(line); tm.hasMatch()) {
                openList(QStringLiteral("ul"));
                const bool checked  = tm.captured(2).compare(QLatin1StringView("x"), Qt::CaseInsensitive) == 0;
                QString    taskText = renderMdInline(tm.captured(3), p);
                if (checked)
                    taskText = QStringLiteral("<s><font color=\"%1\">%2</font></s>").arg(p.textMuted, taskText);
                html += QStringLiteral("<li><font color=\"%1\">%2</font> %3</li>")
                            .arg(checked ? p.success : p.textMuted, checked ? QStringLiteral("☑") : QStringLiteral("☐"), taskText);
                continue;
            }

            if (const auto bm = kBulletRe.match(line); bm.hasMatch()) {
                openList(QStringLiteral("ul"));
                const qsizetype indent = bm.capturedLength(1) / 2;
                const QString   pad    = indent > 0 ? QStringLiteral(" style=\"margin-left:%1px;\"").arg(indent * 14) : QString{};
                html += QStringLiteral("<li%1>%2</li>").arg(pad, renderMdInline(bm.captured(2), p));
                continue;
            }

            if (const auto om = kOrderedRe.match(line); om.hasMatch()) {
                openList(QStringLiteral("ol"));
                html += QStringLiteral("<li>%1</li>").arg(renderMdInline(om.captured(2), p));
                continue;
            }

            closeList();
            html += QStringLiteral("<p style=\"margin-top:2px; margin-bottom:6px;\">%1</p>").arg(renderMdInline(line, p));
        }

        closeList();
        if (inCode)
            flushCode();
        result.html = std::move(html);
        return result;
    }

} // namespace loaf
