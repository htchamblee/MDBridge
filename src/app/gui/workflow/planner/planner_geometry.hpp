#pragma once
// The geometry of the plan canvas (MDATK v0.0.4.1 gui/planner.py:38-62, 95-163, 230-335): boxes
// 236 units wide, a 26-unit header with the step's title and a status dot, a 20-unit line with the
// step's box text, one 18-unit row per port (inputs on the left edge, outputs on the right, sharing
// rows), notes as yellow boxes as tall as their text (at most 12 lines); connections as cubic
// curves between the ports; positions snapped to a 10-unit grid. Model units are pixels at zoom 1
// (the plan's x / y). Text sizes are pixels too, so a box looks the same at every interface scale
// (the canvas is drawn in device-independent pixels); every text is elided to its place.
//
// layoutBox computes where each part of a box goes; the canvas draws that, and the tests check it
// (nothing outside its box, no two labels on top of each other).

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <QColor>
#include <QFont>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QStringList>

#include "mdbridge/core/project.hpp"
#include "mdbridge/core/step_types.hpp"

namespace mdbridge::app::workflow_gui {

inline constexpr double kNodeWidth = 236.0;   // NODE_W
inline constexpr double kHeadHeight = 26.0;   // HEAD_H
inline constexpr double kDescHeight = 20.0;   // DESC_H
inline constexpr double kPortHeight = 18.0;   // PORT_H
inline constexpr double kPortRadius = 5.0;    // PORT_R
inline constexpr double kGrid = 10.0;         // GRID
inline constexpr double kMinZoom = 0.4;
inline constexpr double kMaxZoom = 2.0;
inline constexpr int kNoteLines = 12;

// Colours of MDATK's canvas (CATEGORY_COLORS, KIND_COLORS, STATUS_COLORS) and LEVEL_COLORS of the
// details pane and status line.
QColor categoryColour(const std::string& category);
QColor kindColour(const std::string& kind);
QColor statusColour(std::string_view level);   // error, warning, info, ok
QColor levelTextColour(std::string_view level);  // #c01c28, #b56a00, #1a5fb4

// The fonts of the canvas: `pixels` high (Cairo's font size), from the application's family.
QFont canvasFont(double pixels, bool bold, double logicalDpi);

// What a box shows, from the node and its resolved step (the canvas gathers it).
struct BoxContent {
    std::string tool;
    std::string category;
    QString title;       // stepTitle (or the note's title, "Note" when empty)
    QString description; // the generator's describe() (box text)
    std::string level = "ok";
    bool note = false;
    QStringList noteLines;  // the note's text lines (at most kNoteLines)
    std::vector<core::Port> inputs;
    std::vector<core::Port> outputs;
    std::vector<std::string> connectedInputs;  // input ports fed by a connection
    std::vector<std::string> chosenInputs;     // input ports with a hand-picked file
};

struct PortItem {
    std::string name;
    bool output = false;
    QPointF centre;
    QColor colour;
    bool missing = false;  // a required input nothing feeds (red ring)
    QString label;         // elided; "label *" for a required input
    QPointF baseline;      // where the label is drawn (its left end)
    QRectF labelRect;      // the label's extent
};

struct BoxLayout {
    QRectF box;
    bool note = false;
    QColor header;
    QString title;
    QPointF titleBaseline;
    QRectF titleRect;
    QPointF statusCentre;
    double statusRadius = 5.5;
    QColor status;
    QString description;
    QPointF descriptionBaseline;
    QRectF descriptionRect;
    std::vector<PortItem> ports;
    std::vector<std::pair<QString, QPointF>> noteLines;  // text, baseline
    std::vector<QRectF> noteLineRects;
};

// node_size: (236, 26 + 20 + rows * 18 + 8) with rows = the larger port count (at least 1); a note
// (236, 26 + 14 * lines + 12), lines = its text lines (1 ... 12).
std::pair<double, double> boxSize(const BoxContent& content);

// Where each part of a box at (x, y) goes, the texts elided to their room (MDATK's _text max_w):
// title from x + 9 to w - 34, box text to w - 18, input labels to w / 2 - 14 (w - 24 below the
// last output), output labels right-aligned at w - 10 to w / 2 - 14. `logicalDpi` of the device
// it is drawn on (QPaintDevice::logicalDpiY).
BoxLayout layoutBox(const BoxContent& content, double x, double y, double logicalDpi);

// port_pos: the centre of port `index` of a box at (x, y).
QPointF portCentre(double x, double y, int index, bool output);

// edge_points: the cubic curve from an output at `a` to an input at `b` (control points dx =
// max(40, |b.x - a.x| / 2) to the right of a and left of b).
struct Curve {
    QPointF p0, p1, p2, p3;
};
Curve edgeCurve(QPointF a, QPointF b);
// The curve sampled at 41 points, as edge_at hit-tests it.
double distanceToCurve(const Curve& curve, QPointF point);

// round(v / 10) * 10, never below 0 (a dragged box).
double snapToGrid(double value);

}  // namespace mdbridge::app::workflow_gui
