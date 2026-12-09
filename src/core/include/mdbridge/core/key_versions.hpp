#pragma once

// Which MDATK release has each key MDBridge writes into a project file (owner decision D3 of
// milestone 9): a saved file declares as its mdatk_version the lowest MDATK version that has every
// key the file uses, so MDATK v0.0.4.1 keeps opening a project that holds none of the later keys.
// docs/DIFFERENCES.md PRJ-15.

#include <span>
#include <string>
#include <string_view>

#include "mdbridge/core/value.hpp"

namespace mdbridge::core {

struct Project;

// One key MDBridge writes that MDATK v0.0.4.1 does not have under that name. `key` is
//   "workflow.parallel"           a path of the parameter model (list items left out), as toPlain writes it
//   "amber-build:pbradii"         a setting of a built-in step type; inside a repeated section's records
//                                 "<tool>:<section>.<option>"
//   "input-file:kind=dcd"         a value of a choice setting
// Every other key MDBridge writes is v0.0.4.1's: tests/core/test_key_versions.cpp checks each against
// the keys MDATK v0.0.4.1 writes (tests/data/key-versions, tests/parity/make_key_sets.py) and each entry's
// version against those of MDATK 0.1.1 and 0.1.4.1. tests/parity/improvements_versions.py has the same
// table (regenerate_all.py compares them).
struct KeyVersion {
    std::string_view key;
    // the lowest MDATK release that has the key; "" for MDBridge's own keys, which no MDATK has (MDATK
    // drops them with a warning): they raise the version of no file
    std::string_view version;
    // MDATK's name of a key MDBridge writes under another name (TERM-02), else ""
    std::string_view mdatkName;
    // where the version comes from (MDATK's CHANGELOG.md and code; the DIFFERENCES item)
    std::string_view source;
};

std::span<const KeyVersion> keyVersions();
const KeyVersion* keyVersion(std::string_view key);

// The lowest MDATK version whose project files have every key of `plain` (a project's toPlain, or
// a part of it with its keys from the root): kMdatkReference ("0.0.4.1") raised by each key of
// keyVersions() it holds (the settings of a node by its tool). Keys the table does not name are
// v0.0.4.1's, MDBridge's own (user step types' settings) or kept from a later MDATK's file
// (PRJ-09), whose own version a save keeps (writtenMdatkVersion).
std::string requiredMdatkVersion(const Value& plain);
std::string requiredMdatkVersion(const Project& project);

// Versions compared component by component (split at '.'), each by its leading number and then the
// rest as text ("0.0.3d" > "0.0.3"), a missing component lowest ("0.0.4" < "0.0.4.1"). A text that
// starts with no number is no version: false either way.
bool laterMdatkVersion(std::string_view version, std::string_view than);

}  // namespace mdbridge::core
