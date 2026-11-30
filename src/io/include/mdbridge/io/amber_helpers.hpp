#pragma once
// The two Amber preparation helpers of MDATK's amber-build, in C++ (milestone 8 W0-D,
// docs/specs/m8-plan.md section 2): `mdbridge amber cp-lib` and `mdbridge amber tip4p2005` run these.
//
// * cp: mdatk/workflows/scripts/cp_retype.py (MDATK 0.0.4.1, unchanged to 0.1.2). AmberTools' RNA.lib
//   with the CP phosphate oxygen types of Steinbrecher, Latzer & Case 2012 (OP1 / OP2 typed O2 become
//   OP, O5' / O3' typed OS become OR; 5' / 3' hydroxyls keep OH), frcmod.cp (the CP masses, every
//   bonded term of parm10.dat with O2 / OS repeated for OP / OR, the CP Lennard-Jones values) and, when
//   AmberTools has dat/leap/parm/lj_1264_pol.dat, lj_1264_pol_cp.dat (OP / OR with the
//   polarizabilities of O2 / OS) for ParmEd's add12_6_4.
// * tip4p2005: mdatk/workflows/scripts/tip4p2005.py (likewise unchanged). The TIP4P/2005 water of Abascal &
//   Vega 2005 for tleap: tip4p2005box.off (AmberTools' TIP4PEWBOX renamed TIP4P2005BOX, the M sites moved to
//   d_OM along the H-O-H bisector, the TIP4P/2005 charges; and a one-molecule unit TIP4P2005) and
//   frcmod.tip4p2005.
//
// Output, messages and exit statuses are the helpers' (`python3 <helper>.py "$AMBERHOME" .`), byte for byte
// on the same input files, with the fixes of docs/DIFFERENCES.md AM-04 (cp) and AM-05 (tip4p2005). The
// published numbers come from data/sources/nbfix/cp_types.tsv and tip4p2005.tsv (tests check them); no
// AmberTools file is bundled: the helpers read the user's AmberTools files where they run (or, in cluster
// mode, the copies a cluster stage packed: amberFiles() names them).
//
// Text in and out is UTF-8 with LF line ends (what a Python text-mode read leaves); the functions on texts
// throw core::ValueError with the helpers' messages (Python's ValueError).

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace mdbridge::io::amber {

// A helper run: the exit status (0 written, 1 an error), what it printed on standard error (one line:
// "<output_dir>: ... written", or "ERROR: <message>") and the files written, in order (paths as given).
struct HelperRun {
    int status = 0;
    std::string messages;
    std::vector<std::string> written;
};

namespace cp {

// A CP phosphate oxygen type (data/sources/nbfix/cp_types.tsv): the type it replaces, Rmin/2 (Å), epsilon
// (kcal/mol), and the mass and polarizability columns of its MASS line, as written.
struct CpType {
    std::string_view type;
    std::string_view replaces;
    double rminHalf;
    double epsilon;
    std::string_view mass;
    std::string_view polarizability;
};
std::span<const CpType> cpTypes();  // OP (replaces O2), OR (replaces OS)

// retype_lib: the library text with the CP types, and the number of atom rows retyped to OP and OR (rows
// of the .atoms and .atomspertinfo tables).
struct Retyped {
    std::string text;
    long long op = 0;
    long long or_ = 0;
};
Retyped retypeLibrary(std::string_view libraryText);

// cp_terms: the BOND / ANGLE / DIHE / IMPROPER lines of a parm*.dat text that contain O2 or OS, repeated for
// every choice of their O2 / OS replaced by OP / OR (multi-term dihedrals kept together; a variant whose
// types, or their reverse, came before is left out). Throws core::ValueError (readParmBlocks, AM-04).
struct CpTerms {
    std::vector<std::string> bond, angle, dihedral, improper;
};
CpTerms cpTerms(std::string_view parmText);
// frcmod_text: frcmod.cp. Throws as cpTerms.
std::string frcmodText(std::string_view parmText);
// pol_table: the text with an OP and an OR row after it, holding the polarizabilities of O2 and OS (each
// only when the text has it).
std::string polTable(std::string_view polText);

// The AmberTools files read, relative to $AMBERHOME (lj_1264_pol.dat optional).
std::vector<std::string> amberFiles();

// main([amberhome, outputDir]): reads $AMBERHOME/dat/leap/lib/RNA.lib, parm/parm10.dat and (when it is a
// file) parm/lj_1264_pol.dat; writes RNA_CP.lib, frcmod.cp and lj_1264_pol_cp.dat into outputDir (made with
// its parents). Paths are UTF-8 and appear in messages as given; they join with '/' (posixpath).
HelperRun run(std::string_view amberhome, std::string_view outputDir);

}  // namespace cp

namespace tip4p2005 {

// The TIP4P/2005 model (data/sources/nbfix/tip4p2005.tsv): epsilon/k (K), sigma (Å), q(H) (e; q(M) =
// -2 q(H)), d_OM (Å), r_OH (Å), the H-O-H angle (degrees), and the gas constant the helper converts
// epsilon with (kcal/(mol K)).
struct Model {
    double epsilonOverK;
    double sigma;
    double chargeH;
    double distanceOM;
    double distanceOH;
    double angleHOH;
    double gasConstant;
};
const Model& model();
inline constexpr std::string_view kBoxUnit = "TIP4P2005BOX";
inline constexpr std::string_view kUnit = "TIP4P2005";

// frcmod_text: frcmod.tip4p2005.
std::string frcmodText();
// off_text: tip4p2005box.off from the text of AmberTools' tip4pewbox.off. Throws core::ValueError: MDATK's
// "not AmberTools' tip4pewbox.off (expected the single unit TIP4PEWBOX)", "unexpected atom order in
// TIP4PEWBOX (want O, H1, H2, EPW per water)", "TIP4PEWBOX atom and position counts differ", Python's
// "could not convert string to float: 'x'", and AM-05's (where MDATK crashed or kept the wrong charges).
std::string libraryText(std::string_view tip4pewboxText);

// The box file read for `source`: $AMBERHOME/dat/leap/lib/tip4pewbox.off when it is a directory, else
// `source` itself.
std::string boxPath(std::string_view source);
// The AmberTools file read, relative to $AMBERHOME.
std::vector<std::string> amberFiles();

// main([source, outputDir]): writes tip4p2005box.off and frcmod.tip4p2005 into outputDir (made with its
// parents).
HelperRun run(std::string_view source, std::string_view outputDir);

}  // namespace tip4p2005

}  // namespace mdbridge::io::amber
