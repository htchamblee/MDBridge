#include "gui/workflow/planner/planner_canvas.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include <QAccessible>
#include <QAction>
#include <QContextMenuEvent>
#include <QFocusEvent>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPaintEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QStyle>
#include <QStyleOptionFocusRect>
#include <QToolTip>
#include <QWheelEvent>

#include "gui/workflow/planner/planner_widget.hpp"
#include "mdbridge/core/step_types.hpp"
#include "mdbridge/workflow/plan.hpp"

namespace mdbridge::app::workflow_gui {

namespace {

constexpr int kKeyBurstMs = 500;  // keyboard moves at most this far apart are one undo step (as WN-13)

QString qs(const std::string& text) { return QString::fromStdString(text); }

bool sameEdge(const core::PlanEdge& a, const core::PlanEdge& b) {
    return a.source == b.source && a.output == b.output && a.target == b.target && a.input == b.input;
}

const char* kCanvasDescription =
    "The plan's steps as boxes and their connections. Mouse: drag a box to move it, drag from an output (right "
    "edge) to an input (left edge) to connect steps, double-click a box to edit it in the wizard, right-click for "
    "its menu, Ctrl+wheel zooms. Keys: arrows select the nearest box, Shift+arrows move it, Page Up / Page Down "
    "select connections, Enter edits the box in the wizard, Delete deletes the selection, + and - zoom, the Menu "
    "key or Shift+F10 opens the menu with Connect.";

}  // namespace

PlannerCanvas::PlannerCanvas(PlannerWidget& planner, QWidget* parent) : QWidget(parent), m_planner(planner) {
    setObjectName(QStringLiteral("planner.canvas"));
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setAutoFillBackground(false);
    setAccessibleName(QStringLiteral("Plan canvas"));
    setAccessibleDescription(QString::fromLatin1(kCanvasDescription));
    m_keyMoveEnd.setSingleShot(true);
    m_keyMoveEnd.setInterval(kKeyBurstMs);
    connect(&m_keyMoveEnd, &QTimer::timeout, this, [this] { m_planner.endKeyboardMove(); });
    updateSize();
}

PlannerCanvas::~PlannerCanvas() = default;

// ---- zoom -------------------------------------------------------------------------------------

void PlannerCanvas::setZoom(double zoom) {
    m_zoom = std::clamp(zoom, kMinZoom, kMaxZoom);
    updateSize();
    update();
}

// ---- selection --------------------------------------------------------------------------------

void PlannerCanvas::selectNode(const std::string& nodeId) {
    m_selected = nodeId;
    m_selectedEdge.reset();
    update();
    announce();
    emit selectionChanged();
}

void PlannerCanvas::selectEdge(const core::PlanEdge& edge) {
    m_selected.clear();  // a connection alone (MDATK 0.0.15: a box selected before must not go with it)
    m_selectedEdge = edge;
    update();
    announce();
    emit selectionChanged();
}

void PlannerCanvas::clearSelection() {
    m_selected.clear();
    m_selectedEdge.reset();
    update();
    announce();
    emit selectionChanged();
}

void PlannerCanvas::dropMissingSelection() {
    const core::WorkflowParams& wf = m_planner.workflow();
    bool changed = false;
    if (!m_selected.empty() && m_planner.node(m_selected) == nullptr) {
        m_selected.clear();
        changed = true;
    }
    if (m_selectedEdge) {
        const bool present = std::any_of(wf.edges.begin(), wf.edges.end(),
                                         [&](const core::PlanEdge& e) { return sameEdge(e, *m_selectedEdge); });
        if (!present) {
            m_selectedEdge.reset();
            changed = true;
        }
    }
    if (m_drag.mode == DragMode::Move && m_planner.node(m_drag.node) == nullptr) {
        m_drag = Drag{};
    }
    if (changed) {
        announce();
        emit selectionChanged();
    }
}

void PlannerCanvas::announce() {
    QString what;
    if (const core::PlanNode* n = m_selected.empty() ? nullptr : m_planner.node(m_selected)) {
        const BoxContent c = m_planner.boxContent(*n);
        what = QStringLiteral("Selected step: ") + c.title;
        if (!c.note) {
            what += QStringLiteral(" (") + QString::fromStdString(c.level == "ok" ? std::string("no issues") : c.level) +
                    QStringLiteral(")");
        }
    } else if (m_selectedEdge) {
        what = QStringLiteral("Selected connection: ") + m_planner.edgeText(*m_selectedEdge);
    }
    const QString description = (what.isEmpty() ? QString() : what + QStringLiteral(". ")) +
                                QString::fromLatin1(kCanvasDescription);
    if (description != accessibleDescription()) {
        setAccessibleDescription(description);
        QAccessibleEvent event(this, QAccessible::DescriptionChanged);
        QAccessible::updateAccessibility(&event);
    }
}

// ---- geometry ---------------------------------------------------------------------------------

BoxLayout PlannerCanvas::boxLayout(const core::PlanNode& node) const {
    double x = node.x, y = node.y;
    if (m_drag.mode == DragMode::Move && m_drag.node == node.id) {
        x = m_drag.x;
        y = m_drag.y;
    }
    return layoutBox(m_planner.boxContent(node), x, y, logicalDpiY());
}

QRectF PlannerCanvas::nodeRect(const core::PlanNode& node) const {
    const auto [w, h] = boxSize(m_planner.boxContent(node));
    double x = node.x, y = node.y;
    if (m_drag.mode == DragMode::Move && m_drag.node == node.id) {
        x = m_drag.x;
        y = m_drag.y;
    }
    return {x, y, w, h};
}

std::optional<QPointF> PlannerCanvas::portPosition(std::string_view nodeId, std::string_view port, bool output) const {
    const core::PlanNode* n = m_planner.node(nodeId);
    if (n == nullptr) {
        return std::nullopt;
    }
    const auto [ins, outs] = m_planner.ports(*n);
    const std::vector<core::Port>& list = output ? outs : ins;
    const QRectF r = nodeRect(*n);
    for (std::size_t k = 0; k < list.size(); ++k) {
        if (list[k].name == port) {
            return portCentre(r.x(), r.y(), static_cast<int>(k), output);
        }
    }
    return std::nullopt;
}

QPointF PlannerCanvas::planExtent() const {
    double right = 0.0, bottom = 0.0;
    for (const core::PlanNode& n : m_planner.workflow().nodes) {
        const QRectF r = nodeRect(n);
        right = std::max(right, r.right());
        bottom = std::max(bottom, r.bottom());
    }
    return {right, bottom};
}

void PlannerCanvas::updateSize() {
    double w = 1200.0, h = 800.0;
    for (const core::PlanNode& n : m_planner.workflow().nodes) {
        const QRectF r = nodeRect(n);
        w = std::max(w, r.right() + 400.0);
        h = std::max(h, r.bottom() + 300.0);
    }
    QSize size(static_cast<int>(w * m_zoom), static_cast<int>(h * m_zoom));
    if (const QScrollArea* scroll = m_planner.scrollArea()) {  // at least the visible area (MDATK's drawing area)
        size = size.expandedTo(scroll->viewport()->size());
    }
    if (size != this->size()) {
        setFixedSize(size);
    }
}

void PlannerCanvas::ensureNodeVisible(const std::string& nodeId) {
    const core::PlanNode* n = m_planner.node(nodeId);
    QScrollArea* scroll = m_planner.scrollArea();
    if (n == nullptr || scroll == nullptr) {
        return;
    }
    const QRectF r = nodeRect(*n);
    const QPointF centre = toWidget(r.center());
    const int xMargin = static_cast<int>(r.width() * m_zoom / 2) + 20;
    const int yMargin = static_cast<int>(r.height() * m_zoom / 2) + 20;
    scroll->ensureVisible(static_cast<int>(centre.x()), static_cast<int>(centre.y()), xMargin, yMargin);
}

// ---- hit tests --------------------------------------------------------------------------------

std::vector<const core::PlanNode*> PlannerCanvas::drawOrder() const {
    std::vector<const core::PlanNode*> out;
    const core::PlanNode* top = nullptr;
    for (const core::PlanNode& n : m_planner.workflow().nodes) {
        const bool lifted = (m_drag.mode == DragMode::Move && n.id == m_drag.node) ||
                            (m_drag.mode != DragMode::Move && n.id == m_selected);
        if (lifted && top == nullptr) {
            top = &n;
        } else {
            out.push_back(&n);
        }
    }
    if (top != nullptr) {
        out.push_back(top);
    }
    return out;
}

const core::PlanNode* PlannerCanvas::nodeAt(QPointF model) const {
    const std::vector<const core::PlanNode*> order = drawOrder();
    for (auto it = order.rbegin(); it != order.rend(); ++it) {
        if (nodeRect(**it).adjusted(0, 0, 0.001, 0.001).contains(model)) {
            return *it;
        }
    }
    return nullptr;
}

std::optional<PlannerCanvas::PortHit> PlannerCanvas::portAt(QPointF model) const {
    const std::vector<const core::PlanNode*> order = drawOrder();
    for (auto it = order.rbegin(); it != order.rend(); ++it) {
        const core::PlanNode& n = **it;
        const auto [ins, outs] = m_planner.ports(n);
        const QRectF r = nodeRect(n);
        for (const bool output : {true, false}) {
            const std::vector<core::Port>& list = output ? outs : ins;
            for (std::size_t k = 0; k < list.size(); ++k) {
                const QPointF c = portCentre(r.x(), r.y(), static_cast<int>(k), output);
                if (std::hypot(c.x() - model.x(), c.y() - model.y()) <= kPortRadius + 5) {
                    return PortHit{n.id, list[k], output};
                }
            }
        }
    }
    return std::nullopt;
}

std::optional<core::PlanEdge> PlannerCanvas::edgeAt(QPointF model) const {
    std::optional<core::PlanEdge> best;
    double bestDistance = 7.0;
    for (const core::PlanEdge& e : m_planner.workflow().edges) {
        const std::optional<QPointF> a = portPosition(e.source, e.output, true);
        const std::optional<QPointF> b = portPosition(e.target, e.input, false);
        if (!a || !b) {
            continue;
        }
        const double d = distanceToCurve(edgeCurve(*a, *b), model);
        if (d < bestDistance) {
            best = e;
            bestDistance = d;
        }
    }
    return best;
}

// ---- drawing ----------------------------------------------------------------------------------

void PlannerCanvas::paintEvent(QPaintEvent* event) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.fillRect(event->rect(), QColor::fromRgbF(0.965f, 0.961f, 0.957f));
    painter.scale(m_zoom, m_zoom);
    const QRectF visible = QRectF(event->rect()).adjusted(-2, -2, 2, 2);
    const QRectF model(toModel(visible.topLeft()), toModel(visible.bottomRight()));
    // the dot grid
    const QColor dot = QColor::fromRgbF(0.82f, 0.81f, 0.80f);
    const int step = 20;
    const int x0 = static_cast<int>(std::floor(model.left() / step)) * step;
    const int y0 = static_cast<int>(std::floor(model.top() / step)) * step;
    for (int gx = std::max(0, x0); gx <= model.right(); gx += step) {
        for (int gy = std::max(0, y0); gy <= model.bottom(); gy += step) {
            painter.fillRect(QRectF(gx, gy, 1, 1), dot);
        }
    }
    const core::WorkflowParams& wf = m_planner.workflow();
    if (wf.nodes.empty()) {
        painter.setPen(QColor::fromRgbF(0.45f, 0.45f, 0.45f));
        painter.setFont(canvasFont(14.0, false, logicalDpiY()));
        painter.drawText(QPointF(40, 60), QStringLiteral("Empty plan: add steps with 'Add step' or start from a template."));
        painter.drawText(QPointF(40, 84),
                         QStringLiteral("Drag from an output (right edge) to an input (left edge) to connect steps."));
    } else {
        for (const core::PlanEdge& e : wf.edges) {
            drawEdge(painter, e, m_selectedEdge && sameEdge(e, *m_selectedEdge));
        }
        for (const core::PlanNode* n : drawOrder()) {
            drawBox(painter, *n);
        }
    }
    if (m_drag.mode == DragMode::Connect) {
        QPen pen(QColor::fromRgbF(0.2f, 0.2f, 0.2f), 1.5);
        pen.setDashPattern({5.0 / 1.5, 4.0 / 1.5});
        painter.setPen(pen);
        painter.setBrush(Qt::NoBrush);
        const double dx = std::max(40.0, std::abs(m_drag.pos.x() - m_drag.start.x()) / 2) * (m_drag.output ? 1 : -1);
        QPainterPath path(m_drag.start);
        path.cubicTo(m_drag.start + QPointF(dx, 0), m_drag.pos - QPointF(dx, 0), m_drag.pos);
        painter.drawPath(path);
    }
    // the keyboard focus: around the selection, or the visible part of the canvas
    if (hasFocus()) {
        painter.resetTransform();
        QStyleOptionFocusRect option;
        option.initFrom(this);
        option.backgroundColor = QColor::fromRgbF(0.965f, 0.961f, 0.957f);
        if (const core::PlanNode* n = m_selected.empty() ? nullptr : m_planner.node(m_selected)) {
            const QRectF r = nodeRect(*n);
            option.rect = QRectF(toWidget(r.topLeft()), toWidget(r.bottomRight())).toAlignedRect().adjusted(-4, -4, 4, 4);
        } else {
            option.rect = visibleRegion().boundingRect().adjusted(1, 1, -2, -2);
        }
        style()->drawPrimitive(QStyle::PE_FrameFocusRect, &option, &painter, this);
    }
}

void PlannerCanvas::drawEdge(QPainter& painter, const core::PlanEdge& e, bool selected) const {
    const std::optional<QPointF> a = portPosition(e.source, e.output, true);
    const std::optional<QPointF> b = portPosition(e.target, e.input, false);
    if (!a || !b) {
        return;
    }
    std::string kind = "text";
    if (const core::PlanNode* src = m_planner.node(e.source)) {
        for (const core::Port& p : m_planner.ports(*src).second) {
            if (p.name == e.output && !p.kinds.empty()) {
                kind = p.kinds.front();
            }
        }
    }
    QColor colour = kindColour(kind);
    colour.setAlphaF(0.85f);
    const Curve c = edgeCurve(*a, *b);
    QPainterPath path(c.p0);
    path.cubicTo(c.p1, c.p2, c.p3);
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(selected ? QColor::fromRgbF(0.10f, 0.37f, 0.71f) : colour, selected ? 4.0 : 2.2));
    painter.drawPath(path);
}

void PlannerCanvas::drawBox(QPainter& painter, const core::PlanNode& node) const {
    const BoxLayout box = boxLayout(node);
    const bool selected = node.id == m_selected;
    const QColor blue = QColor::fromRgbF(0.10f, 0.37f, 0.71f);
    QPainterPath outline;
    outline.addRoundedRect(box.box, 7.0, 7.0);
    if (box.note) {
        painter.fillPath(outline, QColor::fromRgbF(1.0f, 0.965f, 0.75f));
        painter.strokePath(outline, QPen(selected ? blue : QColor::fromRgbF(0.80f, 0.72f, 0.35f), selected ? 2.5 : 1.0));
        painter.setFont(canvasFont(11.0, true, logicalDpiY()));
        painter.setPen(QColor::fromRgbF(0.35f, 0.30f, 0.10f));
        painter.drawText(box.titleBaseline, box.title);
        painter.setFont(canvasFont(10.0, false, logicalDpiY()));
        painter.setPen(QColor::fromRgbF(0.25f, 0.22f, 0.10f));
        for (const auto& [text, at] : box.noteLines) {
            painter.drawText(at, text);
        }
        return;
    }
    QPainterPath shadow;
    shadow.addRoundedRect(box.box.translated(2, 3), 7.0, 7.0);
    painter.fillPath(shadow, QColor(0, 0, 0, 31));
    painter.fillPath(outline, Qt::white);
    // the header, clipped to the rounded box
    painter.save();
    painter.setClipPath(outline);
    painter.fillRect(QRectF(box.box.x(), box.box.y(), box.box.width(), kHeadHeight), box.header);
    painter.restore();
    painter.strokePath(outline, QPen(selected ? blue : QColor::fromRgbF(0.60f, 0.60f, 0.59f), selected ? 2.5 : 1.0));
    painter.setFont(canvasFont(11.0, true, logicalDpiY()));
    painter.setPen(Qt::white);
    painter.drawText(box.titleBaseline, box.title);
    painter.setBrush(box.status);
    painter.setPen(QPen(Qt::white, 1.2));
    painter.drawEllipse(box.statusCentre, box.statusRadius, box.statusRadius);
    painter.setFont(canvasFont(9.5, false, logicalDpiY()));
    painter.setPen(QColor::fromRgbF(0.35f, 0.35f, 0.35f));
    painter.drawText(box.descriptionBaseline, box.description);
    const QFont plain = canvasFont(9.5, false, logicalDpiY());
    const QFont bold = canvasFont(9.5, true, logicalDpiY());
    for (const PortItem& p : box.ports) {
        painter.setBrush(p.colour);
        painter.setPen(QPen(p.missing ? QColor::fromRgbF(0.75f, 0.11f, 0.16f) : QColor(Qt::white), p.missing ? 2.0 : 1.2));
        painter.drawEllipse(p.centre, kPortRadius, kPortRadius);
        const bool hover = m_hover && m_hover->node == node.id && m_hover->port.name == p.name && m_hover->output == p.output;
        painter.setFont(hover ? bold : plain);
        painter.setPen(QColor::fromRgbF(0.15f, 0.15f, 0.15f));
        QPointF at = p.baseline;
        if (p.output && !hover) {  // right-aligned: the bold extent was measured
            at.setX(p.labelRect.right() - QFontMetricsF(plain).horizontalAdvance(p.label));
        }
        painter.drawText(at, p.label);
    }
}

// ---- mouse ------------------------------------------------------------------------------------

void PlannerCanvas::mousePressEvent(QMouseEvent* event) {
    setFocus(Qt::MouseFocusReason);
    const QPointF m = toModel(event->position());
    if (event->button() == Qt::MiddleButton) {
        if (QScrollArea* scroll = m_planner.scrollArea()) {
            m_drag = Drag{};
            m_drag.mode = DragMode::Pan;
            m_drag.global = event->globalPosition().toPoint();
            m_drag.h = scroll->horizontalScrollBar()->value();
            m_drag.v = scroll->verticalScrollBar()->value();
        }
        return;
    }
    if (event->button() != Qt::LeftButton) {
        return;
    }
    if (const std::optional<PortHit> hit = portAt(m)) {
        m_drag = Drag{};
        m_drag.mode = DragMode::Connect;
        m_drag.node = hit->node;
        m_drag.port = hit->port.name;
        m_drag.output = hit->output;
        m_drag.start = portPosition(hit->node, hit->port.name, hit->output).value_or(m);
        m_drag.pos = m;
        update();
        return;
    }
    if (const core::PlanNode* n = nodeAt(m)) {
        const QRectF r = nodeRect(*n);
        m_drag = Drag{};
        m_drag.mode = DragMode::Move;
        m_drag.node = n->id;
        m_drag.dx = m.x() - r.x();
        m_drag.dy = m.y() - r.y();
        m_drag.x = r.x();
        m_drag.y = r.y();
        selectNode(n->id);
        return;
    }
    m_drag = Drag{};
    if (const std::optional<core::PlanEdge> e = edgeAt(m)) {
        selectEdge(*e);
    } else {
        clearSelection();
    }
}

void PlannerCanvas::mouseMoveEvent(QMouseEvent* event) {
    const QPointF m = toModel(event->position());
    switch (m_drag.mode) {
    case DragMode::None: {
        std::optional<PortHit> hit = portAt(m);
        const bool same = (hit && m_hover && hit->node == m_hover->node && hit->port.name == m_hover->port.name &&
                           hit->output == m_hover->output) ||
                          (!hit && !m_hover);
        if (!same) {
            m_hover = std::move(hit);
            update();
        }
        return;
    }
    case DragMode::Pan:
        if (QScrollArea* scroll = m_planner.scrollArea()) {
            const QPoint d = event->globalPosition().toPoint() - m_drag.global;
            scroll->horizontalScrollBar()->setValue(m_drag.h - d.x());
            scroll->verticalScrollBar()->setValue(m_drag.v - d.y());
        }
        return;
    case DragMode::Move: {
        const double x = snapToGrid(m.x() - m_drag.dx);
        const double y = snapToGrid(m.y() - m_drag.dy);
        if (x != m_drag.x || y != m_drag.y) {
            m_drag.x = x;
            m_drag.y = y;
            update();
        }
        m_drag.moved = true;
        return;
    }
    case DragMode::Connect:
        m_drag.pos = m;
        update();
        return;
    }
}

void PlannerCanvas::mouseReleaseEvent(QMouseEvent* event) {
    if (m_drag.mode == DragMode::None || (event->button() != Qt::LeftButton && m_drag.mode != DragMode::Pan) ||
        (m_drag.mode == DragMode::Pan && event->button() != Qt::MiddleButton)) {
        return;
    }
    const Drag d = m_drag;
    m_drag = Drag{};
    const QPointF m = toModel(event->position());
    if (d.mode == DragMode::Move && d.moved) {
        m_planner.moveNode(d.node, d.x, d.y, true);
    } else if (d.mode == DragMode::Connect) {
        const std::optional<PortHit> hit = portAt(m);
        if (hit && hit->output != d.output) {
            if (d.output) {
                m_planner.connectPorts(d.node, d.port, hit->node, hit->port.name);
            } else {
                m_planner.connectPorts(hit->node, hit->port.name, d.node, d.port);
            }
        }
    }
    update();
}

void PlannerCanvas::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        return;
    }
    m_drag = Drag{};
    if (const core::PlanNode* n = nodeAt(toModel(event->position()))) {
        const std::string id = n->id;
        selectNode(id);
        m_planner.openWizard(id);
    }
}

void PlannerCanvas::wheelEvent(QWheelEvent* event) {
    if (!(event->modifiers() & Qt::ControlModifier)) {
        event->ignore();  // the scroll area scrolls
        return;
    }
    const int dy = event->angleDelta().y();
    if (dy != 0) {
        setZoom(m_zoom * (dy > 0 ? 1.1 : 0.9));
    }
    event->accept();
}

bool PlannerCanvas::event(QEvent* event) {
    if (event->type() == QEvent::ToolTip) {
        auto* help = static_cast<QHelpEvent*>(event);
        if (const std::optional<PortHit> hit = portAt(toModel(help->pos()))) {
            QString kinds;
            for (const std::string& k : hit->port.kinds) {
                kinds += (kinds.isEmpty() ? QString() : QStringLiteral(", ")) + qs(core::kindLabel(k));
            }
            QString text = (hit->output ? QStringLiteral("Output: ") : QStringLiteral("Input: ")) + qs(hit->port.label) +
                           QLatin1Char('\n') + kinds;
            if (!hit->port.tooltip.empty()) {
                text += QLatin1Char('\n') + qs(hit->port.tooltip);
            }
            QToolTip::showText(help->globalPos(), text, this);
        } else {
            QToolTip::hideText();
            event->ignore();
        }
        return true;
    }
    return QWidget::event(event);
}

// ---- keyboard ---------------------------------------------------------------------------------

void PlannerCanvas::keyPressEvent(QKeyEvent* event) {
    const Qt::KeyboardModifiers mods = event->modifiers() & ~Qt::KeypadModifier;
    const int key = event->key();
    int dx = 0, dy = 0;
    switch (key) {
    case Qt::Key_Left: dx = -1; break;
    case Qt::Key_Right: dx = 1; break;
    case Qt::Key_Up: dy = -1; break;
    case Qt::Key_Down: dy = 1; break;
    default: break;
    }
    if (dx != 0 || dy != 0) {
        if (mods & Qt::ShiftModifier) {
            const double stepSize = (mods & Qt::ControlModifier) ? 5 * kGrid : kGrid;
            moveSelectedBy(dx * stepSize, dy * stepSize);
        } else if (mods == Qt::NoModifier) {
            selectInDirection(dx, dy);
        } else {
            QWidget::keyPressEvent(event);
        }
        return;
    }
    switch (key) {
    case Qt::Key_Delete:
    case Qt::Key_Backspace:
        m_planner.deleteSelected();
        return;
    case Qt::Key_Escape:
        if (m_drag.mode != DragMode::None) {
            m_drag = Drag{};
            update();
        } else {
            clearSelection();
        }
        return;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        if (!m_selected.empty()) {
            m_planner.openWizard(m_selected);
        }
        return;
    case Qt::Key_Home:
    case Qt::Key_End: {
        const std::vector<std::string> order = m_planner.boxOrder();
        if (!order.empty()) {
            selectNode(key == Qt::Key_Home ? order.front() : order.back());
            ensureNodeVisible(m_selected);
        }
        return;
    }
    case Qt::Key_PageDown:
    case Qt::Key_PageUp:
        selectEdgeStep(key == Qt::Key_PageDown ? 1 : -1);
        return;
    case Qt::Key_Plus:
    case Qt::Key_Equal:
        setZoom(m_zoom / 0.85);
        return;
    case Qt::Key_Minus:
        setZoom(m_zoom * 0.85);
        return;
    case Qt::Key_Menu:
    case Qt::Key_F10:
        if (key == Qt::Key_F10 && !(mods & Qt::ShiftModifier)) {
            break;
        }
        {
            QPointF at;
            if (const core::PlanNode* n = m_selected.empty() ? nullptr : m_planner.node(m_selected)) {
                at = nodeRect(*n).center();
            } else if (m_selectedEdge) {
                const std::optional<QPointF> a = portPosition(m_selectedEdge->source, m_selectedEdge->output, true);
                const std::optional<QPointF> b = portPosition(m_selectedEdge->target, m_selectedEdge->input, false);
                const Curve c = edgeCurve(a.value_or(QPointF()), b.value_or(QPointF()));
                at = 0.125 * c.p0 + 0.375 * c.p1 + 0.375 * c.p2 + 0.125 * c.p3;  // the curve's middle
            } else {
                at = toModel(QPointF(visibleRegion().boundingRect().center()));
            }
            showMenuAt(at, mapToGlobal(toWidget(at).toPoint()));
        }
        return;
    default:
        break;
    }
    QWidget::keyPressEvent(event);
}

void PlannerCanvas::selectInDirection(int dx, int dy) {
    const core::PlanNode* from = m_selected.empty() ? nullptr : m_planner.node(m_selected);
    if (from == nullptr) {
        const std::vector<std::string> order = m_planner.boxOrder();
        if (!order.empty()) {
            selectNode(order.front());
            ensureNodeVisible(m_selected);
        }
        return;
    }
    const QPointF c = nodeRect(*from).center();
    const core::PlanNode* best = nullptr;
    double bestScore = 0.0;
    for (const core::PlanNode& n : m_planner.workflow().nodes) {
        if (n.id == from->id) {
            continue;
        }
        const QPointF d = nodeRect(n).center() - c;
        const double along = dx != 0 ? d.x() * dx : d.y() * dy;   // ahead in the direction
        const double across = dx != 0 ? std::abs(d.y()) : std::abs(d.x());
        if (along <= 0.0 || across > along * 2.0) {
            continue;
        }
        const double score = along + 2.0 * across;
        if (best == nullptr || score < bestScore) {
            best = &n;
            bestScore = score;
        }
    }
    if (best != nullptr) {
        selectNode(best->id);
        ensureNodeVisible(m_selected);
    }
}

void PlannerCanvas::selectEdgeStep(int step) {
    const std::vector<core::PlanEdge>& edges = m_planner.workflow().edges;
    if (edges.empty()) {
        return;
    }
    const auto count = static_cast<long>(edges.size());
    long k = step > 0 ? 0 : count - 1;
    if (m_selectedEdge) {
        for (long i = 0; i < count; ++i) {
            if (sameEdge(edges[static_cast<std::size_t>(i)], *m_selectedEdge)) {
                k = ((i + step) % count + count) % count;
            }
        }
    }
    selectEdge(edges[static_cast<std::size_t>(k)]);
    if (const std::optional<QPointF> a = portPosition(m_selectedEdge->source, m_selectedEdge->output, true)) {
        if (QScrollArea* scroll = m_planner.scrollArea()) {
            const QPointF w = toWidget(*a);
            scroll->ensureVisible(static_cast<int>(w.x()), static_cast<int>(w.y()), 60, 60);
        }
    }
}

void PlannerCanvas::moveSelectedBy(double dx, double dy) {
    const core::PlanNode* n = m_selected.empty() ? nullptr : m_planner.node(m_selected);
    if (n == nullptr) {
        return;
    }
    const std::string id = n->id;  // `n` points into the plan the move edits
    m_planner.keyboardMove(id, std::max(0.0, n->x + dx), std::max(0.0, n->y + dy));
    m_keyMoveEnd.start();
    ensureNodeVisible(m_selected);
}

// ---- the context menu -------------------------------------------------------------------------

void PlannerCanvas::contextMenuEvent(QContextMenuEvent* event) {
    if (event->reason() == QContextMenuEvent::Keyboard) {
        QKeyEvent menu(QEvent::KeyPress, Qt::Key_Menu, Qt::NoModifier);
        keyPressEvent(&menu);
        return;
    }
    m_drag = Drag{};
    showMenuAt(toModel(QPointF(event->pos())), event->globalPos());
}

void PlannerCanvas::showMenuAt(QPointF model, QPoint global) {
    std::unique_ptr<QMenu> menu = contextMenu(model);
    if (menu && !menu->isEmpty()) {
        menu->exec(global);
    }
    update();
}

std::unique_ptr<QMenu> PlannerCanvas::contextMenu(QPointF model) {
    auto menu = std::make_unique<QMenu>(this);
    menu->setObjectName(QStringLiteral("planner.canvas.menu"));
    menu->setToolTipsVisible(true);
    const auto item = [&menu](QMenu& into, const QString& text, const char* name, auto handler) {
        QAction* action = into.addAction(text);
        action->setObjectName(QString::fromLatin1(name));
        QObject::connect(action, &QAction::triggered, menu.get(), handler);
        return action;
    };
    if (const core::PlanNode* n = nodeAt(model)) {
        const std::string id = n->id;
        selectNode(id);
        const core::StepType* type = m_planner.findType(n->tool);
        if (type != nullptr && type->generates) {
            item(*menu, QStringLiteral("Edit in wizard…"), "planner.menu.wizard", [this, id] { m_planner.openWizard(id); });
            item(*menu, QStringLiteral("Write this step's files"), "planner.menu.write",
                 [this, id] { m_planner.write(std::vector<std::string>{id}); });
            // milestone 9 wave R (MW-03): the step's trajectories into the analysis window
            const std::vector<AnalysisSource> sources = m_planner.analysisSourcesOf(id);
            for (const AnalysisSource& source : sources) {
                const std::string port = source.port;
                QAction* analyseAction = item(*menu,
                                  sources.size() == 1 ? QStringLiteral("Analyse…")
                                                      : QStringLiteral("Analyse: %1…").arg(qs(source.label)),
                                  "planner.menu.analyse", [this, id, port] { m_planner.analyse(id, port); });
                if (sources.size() > 1) analyseAction->setObjectName(QStringLiteral("planner.menu.analyse:") + qs(port));
                analyseAction->setToolTip(QStringLiteral("Open the analysis window on this trajectory and its topology"));
            }
        } else if (n->tool == "mdatk") {
            item(*menu, QStringLiteral("Use for MDBridge analysis"), "planner.menu.use_for_analysis",
                 [this, id] { m_planner.useForAnalysis(id); });
        }
        item(*menu, QStringLiteral("Duplicate"), "planner.menu.duplicate", [this, id] { m_planner.duplicate(id); });
        item(*menu, QStringLiteral("Delete"), "planner.menu.delete", [this] { m_planner.deleteSelected(); });
        addConnectMenus(*menu, *n);
        return menu;
    }
    if (const std::optional<core::PlanEdge> e = edgeAt(model)) {
        selectEdge(*e);
        const core::PlanEdge edge = *e;
        item(*menu, QStringLiteral("Delete connection"), "planner.menu.delete_connection",
             [this, edge] { m_planner.deleteEdge(edge); });
        return menu;
    }
    for (const auto& [category, types] : m_planner.typesByCategory()) {
        QMenu* sub = menu->addMenu(qs(category));
        sub->setToolTipsVisible(true);
        for (const core::StepType* t : types) {
            const std::string tool = t->name;
            QAction* action = sub->addAction(qs(t->label));
            action->setObjectName(QStringLiteral("planner.menu.add.") + qs(tool));
            action->setToolTip(qs(t->description));
            connect(action, &QAction::triggered, menu.get(),
                    [this, tool, model] { m_planner.addStep(tool, snapToGrid(model.x()), snapToGrid(model.y())); });
        }
    }
    return menu;
}

void PlannerCanvas::addConnectMenus(QMenu& menu, const core::PlanNode& node) {
    // the keyboard's way to connect steps (PL-06): each port of this box with the ports of the other
    // boxes that take it, and the connections of this box to select
    const std::vector<PlannerWidget::Candidate> candidates = m_planner.connectionCandidates(node.id);
    const core::WorkflowParams& wf = m_planner.workflow();
    std::vector<core::PlanEdge> own;
    for (const core::PlanEdge& e : wf.edges) {
        if (e.source == node.id || e.target == node.id) {
            own.push_back(e);
        }
    }
    if (candidates.empty() && own.empty()) {
        return;
    }
    menu.addSeparator();
    if (!candidates.empty()) {
        QMenu* outputs = nullptr;
        QMenu* inputs = nullptr;
        for (const PlannerWidget::Candidate& c : candidates) {
            const bool fromHere = c.edge.source == node.id;
            QMenu*& parent = fromHere ? outputs : inputs;
            if (parent == nullptr) {
                parent = menu.addMenu(fromHere ? QStringLiteral("Connect an output") : QStringLiteral("Connect an input"));
                parent->setObjectName(fromHere ? QStringLiteral("planner.menu.connect_output")
                                               : QStringLiteral("planner.menu.connect_input"));
            }
            QAction* action = parent->addAction(c.text);
            const core::PlanEdge edge = c.edge;
            action->setObjectName(QStringLiteral("planner.menu.connect.%1.%2.%3.%4")
                                      .arg(qs(edge.source), qs(edge.output), qs(edge.target), qs(edge.input)));
            connect(action, &QAction::triggered, this,
                    [this, edge] { m_planner.connectPorts(edge.source, edge.output, edge.target, edge.input); });
        }
    }
    if (!own.empty()) {
        QMenu* select = menu.addMenu(QStringLiteral("Select a connection"));
        select->setObjectName(QStringLiteral("planner.menu.select_connection"));
        for (const core::PlanEdge& e : own) {
            QAction* action = select->addAction(m_planner.edgeText(e));
            connect(action, &QAction::triggered, this, [this, e] { selectEdge(e); });
        }
    }
}

void PlannerCanvas::focusInEvent(QFocusEvent* event) {
    QWidget::focusInEvent(event);
    update();
}

void PlannerCanvas::focusOutEvent(QFocusEvent* event) {
    QWidget::focusOutEvent(event);
    update();
}

}  // namespace mdbridge::app::workflow_gui
