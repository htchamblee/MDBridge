#pragma once
// The program around the analysis window when it is a module of RNAdo (milestone 9 wave R, owner
// decision D5 (a); docs/DIFFERENCES.md MW-01): RNAdo is the main window, and the analysis window runs
// in the same process on RNAdo's project document. Everything that belongs to the program rather than
// to the analysis pages is the shell's: the document and its file (open, new, close, save, the
// co-editing with other programs on the same file), recent projects, the project log, About and the
// citations, the output log and the questions. The analysis window without a shell (`mdbridge gui
// --analysis`) does all of that itself, as before.

#include <filesystem>
#include <functional>

#include <QString>

class QWidget;

namespace mdbridge::core {
class ProjectDocument;
}

namespace mdbridge::app {

class Prompter;

class AnalysisShell {
public:
    virtual ~AnalysisShell() = default;

    // The project document both windows edit (owned by the shell, outlives the analysis window).
    virtual core::ProjectDocument& document() = 0;
    // The shell's main window.
    virtual QWidget* shellWindow() = 0;
    // The questions and messages (tests replace them).
    virtual Prompter& prompter() = 0;
    // A line for the shell's output log, callable from any thread and after the shell is gone.
    virtual std::function<void(const QString&)> logSink() = 0;
    // Shows the output log (the analysis window's Ctrl+L).
    virtual void showLog() = 0;

    // The project's file: the shell asks, merges with what other programs saved and writes
    // (false: nothing saved).
    virtual bool saveProject(bool saveAs) = 0;
    virtual void newProject() = 0;
    virtual void closeProject() = 0;
    virtual void chooseAndOpen() = 0;
    virtual bool openPath(const std::filesystem::path& path) = 0;
    // The file changed on disk? (activation of the analysis window)
    virtual void checkDisk() = 0;

    virtual void showProjectLog() = 0;
    virtual void showAbout() = 0;
    virtual void showCitations() = 0;
    virtual void exportCitations() = 0;
};

}  // namespace mdbridge::app
