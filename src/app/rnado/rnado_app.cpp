#include "rnado/rnado_app.hpp"

#include <iostream>
#include <memory>
#include <string_view>
#include <vector>

#include <QApplication>
#include <QIcon>
#include <QImage>
#include <QPixmap>
#include <QString>
#include <QThreadPool>
#include <QTimer>

#include "mdbridge/core/json.hpp"
#include "mdbridge/core/log.hpp"
#include "mdbridge/core/paths.hpp"
#include "mdbridge/render/text_qt.hpp"
#include "mdbridge/version.hpp"
#include "rnado/log_panel.hpp"
#include "gui/main_window.hpp"
#include "rnado/rnado_window.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shobjidl.h>
#endif

namespace mdbridge::app {

namespace {

constexpr int kIconSizes[] = {16, 24, 32, 48, 64, 128, 256, 512};
constexpr int kScreenshotDelayMs = 500;

// RNAdo's icon in the sizes found (W3-F's art in data/icons, compiled in); MDBridge's when none is.
QIcon rnadoIcon() {
    QIcon icon;
    for (int size : kIconSizes) {
        const QString file = QStringLiteral(":/mdbridge/icons/rnado-%1.png").arg(size);
        if (!QPixmap(file).isNull()) icon.addFile(file, QSize(size, size));
    }
    if (icon.isNull()) icon = QIcon(QStringLiteral(":/mdbridge/icons/mdbridge.png"));
    return icon;
}

}  // namespace

int runRnado(const RnadoOptions& options, int& argc, char** argv) {
    const bool asMdbridge = options.asMdbridge;
#ifdef _WIN32
    // RNAdo's own taskbar group and pinned shortcut (the installer's RNAdo shortcut has the same id);
    // started as mdbridge-gui.exe the program's default, as the MDBridge shortcut's
    if (!asMdbridge) SetCurrentProcessExplicitAppUserModelID(L"MDBridge.RNAdo");
#endif
    QApplication::setApplicationName(asMdbridge ? QStringLiteral("MDBridge") : QStringLiteral("RNAdo"));
    QApplication::setApplicationVersion(QString::fromLatin1(kVersion));
    // Wayland's app id, the desktop entry that started it
    QApplication::setDesktopFileName(asMdbridge ? QStringLiteral("mdbridge") : QStringLiteral("rnado"));
    // X11's WM_CLASS is (argv[0]'s name, the application name): "rnado", "RNAdo" also for `mdbridge rnado`;
    // "mdbridge", "MDBridge" for `mdbridge gui`
    std::vector<char*> args(argv, argv + argc);
    static char rnadoName[] = "rnado";
    static char mdbridgeName[] = "mdbridge";
    if (!args.empty()) args[0] = asMdbridge ? mdbridgeName : rnadoName;
    int qtArgc = argc;
    QApplication app(qtArgc, args.data());
    QApplication::setStyle(QStringLiteral("Fusion"));  // as the analysis window (D3)
    QApplication::setWindowIcon(asMdbridge ? QIcon(QStringLiteral(":/mdbridge/icons/mdbridge.png")) : rnadoIcon());
    try {
        render::registerBundledFonts();
        QApplication::setFont(render::interfaceFont(QApplication::font().pointSizeF()));
    } catch (const render::FontError& e) {
        std::cerr << "mdbridge: the bundled fonts: " << e.what() << " (the system's font is used)\n";
    }

    const bool checking = !options.screenshot.empty() || options.quitAfter > 0;
    int code = 0;
    core::LogSink previous = core::setLogSink({});
    {
        rnado::RnadoWindow window;
        window.setAnalysisRenderer(options.renderer);
        // warnings of the libraries in the output log too (0.1.2 LogHandler)
        auto sink = window.logPanel()->sink();
        core::setLogSink([sink, previous](core::LogLevel level, std::string_view message) {
            if (level >= core::LogLevel::Warning) {
                sink(QString::fromUtf8(core::logLevelName(level).data(), static_cast<qsizetype>(core::logLevelName(level).size())) +
                     QStringLiteral(": ") + QString::fromUtf8(message.data(), static_cast<qsizetype>(message.size())));
            }
            if (previous) {
                previous(level, message);
            } else if (level >= core::LogLevel::Warning) {
                std::cerr << core::logLevelName(level) << ": " << message << '\n';
            }
        });
        if (!options.project.empty()) window.startWith(core::pathFromUtf8(options.project));
        window.show();
        if (!checking) {  // D6: the copies of a session that ended without saving
            QTimer::singleShot(0, &window, [&window] { window.offerRecoveries(); });
        }
        if (!options.tool.empty()) {
            const QString tool = QString::fromStdString(options.tool);
            QTimer::singleShot(0, &window, [&window, tool] { window.openTool(tool); });
        }
        if (!options.screenshot.empty()) {
            QTimer::singleShot(kScreenshotDelayMs, &window, [&window, &options] {
                window.logPanel()->flush();
                const QImage image = window.grab().toImage();
                const bool saved = !image.isNull() && image.save(QString::fromStdString(options.screenshot), "PNG");
                const core::Value report = core::Table{
                    {"program", "rnado"},
                    {"title", window.windowTitle().toStdString()},
                    {"width", image.width()},
                    {"height", image.height()},
                    {"image", saved ? core::Value(options.screenshot) : core::Value()},
                    {"log_lines", static_cast<std::int64_t>(window.logPanel()->records().size())},
                    {"analysis_window", window.analysisWindow() != nullptr},
                };
                std::cout << core::toJson(report, -1) << std::endl;
                QApplication::exit(saved ? 0 : 2);
            });
        }
        if (options.quitAfter > 0) {
            QTimer::singleShot(static_cast<int>(options.quitAfter * 1000), &app, &QApplication::quit);
        }
        code = QApplication::exec();
        if (MainWindow* analysis = window.analysisWindow()) analysis->cancelLoad();  // its loads end first
        QThreadPool::globalInstance()->waitForDone();
    }  // the analysis window (with its own log handler) goes with RNAdo's window, before the handler goes
    core::setLogSink(previous);
    return code;
}

}  // namespace mdbridge::app
