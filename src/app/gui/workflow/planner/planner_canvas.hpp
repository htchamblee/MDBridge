#pragma once
// The plan canvas of the Project Planner (MDATK v0.0.4.1 gui/planner.py PlannerCanvas, :67-562):
// the boxes of the plan's steps with their ports, the connections as curves, a dot grid. Mouse as
// MDATK's: a box is selected and dragged with the left button (snapped to the 10-unit grid), a drag
// from a port to a port of the other side connects them, a click on a connection selects it, the
// middle button pans, Ctrl+wheel zooms (0.4 ... 2.0), a double click opens the step in the script
// wizard, the right button opens the context menu (a box: Edit in wizard…, Write this step's files,
// Use for MDBridge analysis, Duplicate, Delete; a connection: Delete connection; the canvas: Add step
// by category). Every change goes through the planner (PlannerWidget), which makes it an edit of the
// project document.
//
// Keyboard (DIFFERENCES PL-06, WN-13: MDATK's canvas has none): with the canvas focused, the arrow
// keys select the nearest box in that direction (Home / End: the first / last box in plan order),
// Shift+arrows move the selected box by one grid step (Ctrl+Shift: five; a burst of keys at most
// 500 ms apart is one undo step), Page Down / Page Up select the next / previous connection, Enter
// opens the selected box in the wizard, Delete or Backspace deletes the selection, + and - zoom,
// Esc clears the selection or cancels a drag, the Menu key or Shift+F10 opens the context menu of the
// selection, whose Connect submenus connect the box's ports to the ports of other boxes that fit.

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <QPoint>
#include <QPointF>
#include <QRectF>
#include <QTimer>
#include <QWidget>

#include "gui/workflow/planner/planner_geometry.hpp"
#include "mdbridge/core/project.hpp"

class QMenu;

namespace mdbridge::app::workflow_gui {

class PlannerWidget;

class PlannerCanvas : public QWidget {
    Q_OBJECT

public:
    explicit PlannerCanvas(PlannerWidget& planner, QWidget* parent = nullptr);
    ~PlannerCanvas() override;

    // ---- zoom ----
    double zoom() const { return m_zoom; }
    // set_zoom: clamped to 0.4 ... 2.0.
    void setZoom(double zoom);

    // ---- selection (a box, a connection, or nothing) ----
    const std::string& selectedNode() const { return m_selected; }
    const std::optional<core::PlanEdge>& selectedEdge() const { return m_selectedEdge; }
    void selectNode(const std::string& nodeId);
    void selectEdge(const core::PlanEdge& edge);
    void clearSelection();
    // After a change of the plan: a selection that no longer exists is dropped.
    void dropMissingSelection();

    // ---- geometry (model units: the plan's x / y at zoom 1) ----
    // The box of `node` as drawn now (a box being dragged at its place under the pointer).
    BoxLayout boxLayout(const core::PlanNode& node) const;
    QRectF nodeRect(const core::PlanNode& node) const;
    // port_pos: the centre of a port, nullopt when the step has no such port.
    std::optional<QPointF> portPosition(std::string_view nodeId, std::string_view port, bool output) const;
    QPointF toWidget(QPointF model) const { return model * m_zoom; }
    QPointF toModel(QPointF widget) const { return widget / m_zoom; }
    // The plan's extent: the right and bottom edges of its boxes (0 for none).
    QPointF planExtent() const;
    // content_size / update_size: the plan plus 400 x 300, at least 1200 x 800, times the zoom, and at
    // least the visible area.
    void updateSize();
    // Scrolls so that the box of `nodeId` is in view.
    void ensureNodeVisible(const std::string& nodeId);

    // ---- hit tests (model units; the topmost box first) ----
    const core::PlanNode* nodeAt(QPointF model) const;
    struct PortHit {
        std::string node;
        core::Port port;
        bool output = false;
    };
    std::optional<PortHit> portAt(QPointF model) const;
    std::optional<core::PlanEdge> edgeAt(QPointF model) const;

    // The context menu for a press at `model` (selecting what is there first), not shown. The
    // canvas shows it with exec(); tests trigger its actions.
    std::unique_ptr<QMenu> contextMenu(QPointF model);

    // The boxes in drawing order (the selected one last, on top).
    std::vector<const core::PlanNode*> drawOrder() const;

signals:
    void selectionChanged();

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    void focusInEvent(QFocusEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;
    bool event(QEvent* event) override;

private:
    enum class DragMode { None, Move, Connect, Pan };
    struct Drag {
        DragMode mode = DragMode::None;
        std::string node;
        // Move: the press point relative to the box, the box's place now
        double dx = 0.0, dy = 0.0, x = 0.0, y = 0.0;
        bool moved = false;
        // Connect: the port pressed and the pointer
        std::string port;
        bool output = false;
        QPointF start, pos;
        // Pan: the press in global coordinates and the scroll bars then
        QPoint global;
        int h = 0, v = 0;
    };

    void drawEdge(QPainter& painter, const core::PlanEdge& edge, bool selected) const;
    void drawBox(QPainter& painter, const core::PlanNode& node) const;
    void selectInDirection(int dx, int dy);
    void selectEdgeStep(int step);
    void moveSelectedBy(double dx, double dy);
    void showMenuAt(QPointF model, QPoint global);
    void addConnectMenus(QMenu& menu, const core::PlanNode& node);
    void announce();  // the accessible description follows the selection

    PlannerWidget& m_planner;
    double m_zoom = 1.0;
    std::string m_selected;
    std::optional<core::PlanEdge> m_selectedEdge;
    Drag m_drag;
    std::optional<PortHit> m_hover;
    QTimer m_keyMoveEnd;  // ends a burst of keyboard moves (one undo step)
};

}  // namespace mdbridge::app::workflow_gui
