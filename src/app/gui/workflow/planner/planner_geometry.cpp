#include "gui/workflow/planner/planner_geometry.hpp"

#include <algorithm>
#include <cmath>
#include <map>

#include <QApplication>
#include <QFontMetricsF>

namespace mdbridge::app::workflow_gui {

namespace {

QColor rgb(double r, double g, double b) { return QColor::fromRgbF(static_cast<float>(r), static_cast<float>(g), static_cast<float>(b)); }

bool contains(const std::vector<std::string>& list, const std::string& item) {
    return std::find(list.begin(), list.end(), item) != list.end();
}

// MDATK's _text: the text on its baseline, elided to `maxWidth` (<= 0: no limit), right-aligned
// at x when `alignRight`
void placeText(const QFont& font, const QString& text, double x, double y, double maxWidth, bool alignRight,
               QString& shown, QPointF& baseline, QRectF& extent) {
    const QFontMetricsF metrics(font);
    shown = maxWidth > 0.0 ? metrics.elidedText(text, Qt::ElideRight, maxWidth) : text;
    const double width = metrics.horizontalAdvance(shown);
    baseline = QPointF(alignRight ? x - width : x, y);
    extent = QRectF(baseline.x(), y - metrics.ascent(), width, metrics.ascent() + metrics.descent());
}

}  // namespace

QColor categoryColour(const std::string& category) {
    static const std::map<std::string, QColor, std::less<>> colours{
        {"Planning", rgb(0.45, 0.45, 0.47)},      {"Structure prediction", rgb(0.50, 0.30, 0.62)},
        {"Amber", rgb(0.85, 0.42, 0.10)},         {"GROMACS", rgb(0.15, 0.55, 0.36)},
        {"Visualisation", rgb(0.13, 0.50, 0.62)}, {"Analysis", rgb(0.10, 0.37, 0.71)},
    };
    const auto it = colours.find(category);
    return it != colours.end() ? it->second : rgb(0.4, 0.4, 0.4);
}

QColor kindColour(const std::string& kind) {
    static const std::map<std::string, QColor, std::less<>> colours{
        {"pdb", rgb(0.10, 0.37, 0.71)},       {"parm7", rgb(0.85, 0.42, 0.10)},  {"rst7", rgb(0.90, 0.65, 0.04)},
        {"nc", rgb(0.15, 0.55, 0.36)},        {"xtc", rgb(0.15, 0.55, 0.36)},    {"dist", rgb(0.57, 0.25, 0.67)},
        {"fasta", rgb(0.08, 0.60, 0.60)},     {"secstruct", rgb(0.08, 0.60, 0.60)}, {"silent", rgb(0.53, 0.37, 0.24)},
        {"map", rgb(0.40, 0.40, 0.40)},       {"top", rgb(0.75, 0.11, 0.16)},    {"gro", rgb(0.75, 0.11, 0.16)},
        {"image", rgb(0.55, 0.55, 0.55)},     {"trafl", rgb(0.53, 0.37, 0.24)},  {"text", rgb(0.55, 0.55, 0.55)},
    };
    const auto it = colours.find(kind);
    return it != colours.end() ? it->second : rgb(0.4, 0.4, 0.4);
}

QColor statusColour(std::string_view level) {
    if (level == "error") return rgb(0.75, 0.11, 0.16);
    if (level == "warning") return rgb(0.90, 0.60, 0.05);
    return rgb(0.20, 0.65, 0.35);
}

QColor levelTextColour(std::string_view level) {
    if (level == "error") return QColor(0xc0, 0x1c, 0x28);
    if (level == "warning") return QColor(0xb5, 0x6a, 0x00);
    return QColor(0x1a, 0x5f, 0xb4);
}

QFont canvasFont(double pixels, bool bold, double logicalDpi) {
    QFont font = QApplication::font();
    font.setPointSizeF(pixels * 72.0 / (logicalDpi > 0.0 ? logicalDpi : 96.0));
    font.setBold(bold);
    return font;
}

std::pair<double, double> boxSize(const BoxContent& content) {
    if (content.note) {
        const auto lines = std::clamp<qsizetype>(content.noteLines.size(), 1, kNoteLines);
        return {kNodeWidth, kHeadHeight + 14.0 * static_cast<double>(lines) + 12.0};
    }
    const std::size_t rows = std::max<std::size_t>({content.inputs.size(), content.outputs.size(), 1});
    return {kNodeWidth, kHeadHeight + kDescHeight + static_cast<double>(rows) * kPortHeight + 8.0};
}

QPointF portCentre(double x, double y, int index, bool output) {
    return {x + (output ? kNodeWidth : 0.0), y + kHeadHeight + kDescHeight + (index + 0.5) * kPortHeight};
}

BoxLayout layoutBox(const BoxContent& content, double x, double y, double logicalDpi) {
    BoxLayout out;
    const auto [w, h] = boxSize(content);
    out.box = QRectF(x, y, w, h);
    out.note = content.note;
    if (content.note) {
        placeText(canvasFont(11.0, true, logicalDpi), content.title, x + 10, y + 18, w - 20, false, out.title,
                  out.titleBaseline, out.titleRect);
        const QFont text = canvasFont(10.0, false, logicalDpi);
        const qsizetype lines = std::min<qsizetype>(content.noteLines.size(), kNoteLines);
        for (qsizetype k = 0; k < lines; ++k) {
            QString shown;
            QPointF baseline;
            QRectF extent;
            placeText(text, content.noteLines[k], x + 10, y + kHeadHeight + 12 + 14.0 * static_cast<double>(k), w - 20,
                      false, shown, baseline, extent);
            out.noteLines.emplace_back(shown, baseline);
            out.noteLineRects.push_back(extent);
        }
        return out;
    }
    out.header = categoryColour(content.category);
    placeText(canvasFont(11.0, true, logicalDpi), content.title, x + 9, y + 17, w - 34, false, out.title,
              out.titleBaseline, out.titleRect);
    out.statusCentre = QPointF(x + w - 13, y + kHeadHeight / 2);
    out.status = statusColour(content.level);
    const QFont small = canvasFont(9.5, false, logicalDpi);
    placeText(small, content.description, x + 9, y + kHeadHeight + 14, w - 18, false, out.description,
              out.descriptionBaseline, out.descriptionRect);
    const QFont bold = canvasFont(9.5, true, logicalDpi);
    for (const bool output : {false, true}) {
        const std::vector<core::Port>& ports = output ? content.outputs : content.inputs;
        for (std::size_t k = 0; k < ports.size(); ++k) {
            const core::Port& p = ports[k];
            PortItem item;
            item.name = p.name;
            item.output = output;
            item.centre = portCentre(x, y, static_cast<int>(k), output);
            item.colour = kindColour(p.kinds.empty() ? std::string("text") : p.kinds.front());
            item.missing = !output && !p.optional && !contains(content.connectedInputs, p.name) &&
                           !contains(content.chosenInputs, p.name);
            const QString label = QString::fromStdString(p.label) + (!output && !p.optional ? QStringLiteral(" *") : QString());
            // inputs and outputs share rows: each label gets its own half of the box (bold when
            // hovered: measured bold, so a hovered label keeps its place)
            if (output) {
                placeText(bold, label, item.centre.x() - 10, item.centre.y() + 4, w / 2 - 14, true, item.label,
                          item.baseline, item.labelRect);
            } else {
                const double room = k < content.outputs.size() ? w / 2 - 14 : w - 24;
                placeText(bold, label, item.centre.x() + 10, item.centre.y() + 4, room, false, item.label,
                          item.baseline, item.labelRect);
            }
            out.ports.push_back(std::move(item));
        }
    }
    return out;
}

Curve edgeCurve(QPointF a, QPointF b) {
    const double dx = std::max(40.0, std::abs(b.x() - a.x()) / 2);
    return {a, QPointF(a.x() + dx, a.y()), QPointF(b.x() - dx, b.y()), b};
}

double distanceToCurve(const Curve& c, QPointF point) {
    double best = 1e300;
    for (int i = 0; i <= 40; ++i) {
        const double t = i / 40.0;
        const double mt = 1 - t;
        const double bx = mt * mt * mt * c.p0.x() + 3 * mt * mt * t * c.p1.x() + 3 * mt * t * t * c.p2.x() + t * t * t * c.p3.x();
        const double by = mt * mt * mt * c.p0.y() + 3 * mt * mt * t * c.p1.y() + 3 * mt * t * t * c.p2.y() + t * t * t * c.p3.y();
        best = std::min(best, std::hypot(bx - point.x(), by - point.y()));
    }
    return best;
}

double snapToGrid(double value) {
    // Python's round(): halves to even, as std::nearbyint in the default rounding mode
    return std::max(0.0, std::nearbyint(value / kGrid) * kGrid);
}

}  // namespace mdbridge::app::workflow_gui
