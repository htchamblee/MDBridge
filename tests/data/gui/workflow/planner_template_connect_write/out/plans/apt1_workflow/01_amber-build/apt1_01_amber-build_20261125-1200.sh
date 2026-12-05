#!/bin/bash
# Amber system build (OL3+CP) - tleap / ParmEd
# Project apt1, step 01 - written by MDBridge <VERSION> on <DATE>.
# MDBridge only writes this script; review it, then run it with: bash apt1_01_amber-build_20261125-1200.sh
# Please cite (AmberTools, OL3 RNA force field, Steinbrecher-Latzer-Case phosphate parameters, SPC/E
# water, Joung-Cheatham monovalent ions, ParmEd, gHBfix19 / NBfix modifications, 0BPh base-phosphate
# adjustment):
#   - Case D. A., Aktulga H. M., Belfon K., Cerutti D. S., Cisneros G. A., Cruzeiro V. W. D.,
#     Forouzesh N., Giese T. J., Götz A. W., Gohlke H., et al. J. Chem. Inf. Model. 2023, 63,
#     6183-6191. doi:10.1021/acs.jcim.3c01153
#   - Cornell W. D., Cieplak P., Bayly C. I., Gould I. R., Merz K. M., Ferguson D. M., Spellmeyer D.
#     C., Fox T., Caldwell J. W., Kollman P. A. J. Am. Chem. Soc. 1995, 117, 5179-5197.
#     doi:10.1021/ja00124a002
#   - Wang J., Cieplak P., Kollman P. A. J. Comput. Chem. 2000, 21, 1049-1074.
#     doi:10.1002/1096-987X(200009)21:12<1049::AID-JCC3>3.0.CO;2-F
#   - Pérez A., Marchán I., Svozil D., Šponer J., Cheatham T. E., Laughton C. A., Orozco M. Biophys.
#     J. 2007, 92, 3817-3829. doi:10.1529/biophysj.106.097782
#   - Zgarbová M., Otyepka M., Šponer J., Mládek A., Banáš P., Cheatham T. E., Jurečka P. J. Chem.
#     Theory Comput. 2011, 7, 2886-2902. doi:10.1021/ct200162x
#   - Steinbrecher T., Latzer J., Case D. A. J. Chem. Theory Comput. 2012, 8, 4405-4412.
#     doi:10.1021/ct300613v
#   - Berendsen H. J. C., Grigera J. R., Straatsma T. P. J. Phys. Chem. 1987, 91, 6269-6271.
#     doi:10.1021/j100308a038
#   - Joung I. S., Cheatham T. E. J. Phys. Chem. B 2008, 112, 9020-9041. doi:10.1021/jp8001614
#   - Shirts M. R., Klein C., Swails J. M., Yin J., Gilson M. K., Mobley D. L., Case D. A., Zhong E.
#     D. J. Comput.-Aided Mol. Des. 2017, 31, 147-161. doi:10.1007/s10822-016-9977-1
#   - Mlýnský V., Kührová P., Bussi G., Otyepka M., Šponer J., Banáš P. J. Chem. Theory Comput.
#     2026, 22, 9154-9166. doi:10.1021/acs.jctc.6c00924
#   - Kührová P., Mlýnský V., Zgarbová M., Krepl M., Bussi G., Best R. B., Otyepka M., Šponer J.,
#     Banáš P. J. Chem. Theory Comput. 2019, 15, 3288-3305. doi:10.1021/acs.jctc.8b00955
#   - Mlýnský V., Kührová P., Stadlbauer P., Krepl M., Otyepka M., Banáš P., Šponer J. J. Chem.
#     Theory Comput. 2023, 19, 8423-8433. doi:10.1021/acs.jctc.3c00990

set -eo pipefail
cd "$(dirname "$0")"

# MDBridge: the mdbridge program on PATH, unless MDBRIDGE names another
MDBRIDGE="${MDBRIDGE:-mdbridge}"
MDBRIDGE_VERSION="$("$MDBRIDGE" --version)" || { echo "ERROR: MDBridge cannot be run ($MDBRIDGE): install it, or set MDBRIDGE to the program" >&2; exit 1; }
echo "$MDBRIDGE_VERSION"
case "$MDBRIDGE_VERSION" in "mdbridge <VERSION> "*) ;; *) echo "WARNING: this script was written by mdbridge <VERSION>; $MDBRIDGE is $MDBRIDGE_VERSION" >&2 ;; esac

# AmberTools data directory (from tleap on PATH when AMBERHOME is not set)
[ -n "${AMBERHOME:-}" ] || command -v tleap > /dev/null || { echo "ERROR: AmberTools not found: AMBERHOME is not set and tleap is not on PATH; set AMBERHOME or put tleap on PATH" >&2; exit 1; }
AMBERHOME="${AMBERHOME:-$(dirname "$(dirname "$(readlink -f "$(command -v tleap)")")")}"
[ -f "$AMBERHOME/dat/leap/lib/RNA.lib" ] || { echo "ERROR: AmberTools data not found under $AMBERHOME; set AMBERHOME" >&2; exit 1; }

# CP phosphate oxygen types (Steinbrecher et al. 2012): RNA_CP.lib + frcmod.cp
"$MDBRIDGE" amber cp-lib "$AMBERHOME" .
[ -s "RNA_CP.lib" ] || { echo "ERROR: mdbridge amber cp-lib did not write RNA_CP.lib" >&2; exit 1; }

# Prepare the starting structure for tleap (hydrogens, 5'-phosphates, TER records)
"$MDBRIDGE" pdb prep {case_dir}/model.pdb apt1_01_prep_20261125-1200.pdb
[ -s "apt1_01_prep_20261125-1200.pdb" ] || { echo "ERROR: mdbridge pdb prep did not write apt1_01_prep_20261125-1200.pdb" >&2; exit 1; }

# L-RNA residue names from the sugar chirality (C1'/C3'/C4'): LA/LC/LG/LU, LA5/LA3 ...
"$MDBRIDGE" pdb clean apt1_01_prep_20261125-1200.pdb -o apt1_01_lrna_20261125-1200.pdb --scheme amber
[ -s "apt1_01_lrna_20261125-1200.pdb" ] || { echo "ERROR: mdbridge pdb clean did not write apt1_01_lrna_20261125-1200.pdb" >&2; exit 1; }

# Solvate and add ions
rm -f apt1_01_tleap_20261125-1200.parm7 apt1_01_tleap_20261125-1200.rst7
tleap -f apt1_01_tleap_20261125-1200.leap | tee apt1_01_tleap_20261125-1200.log
[ -s "apt1_01_tleap_20261125-1200.parm7" ] || { echo "ERROR: tleap did not write apt1_01_tleap_20261125-1200.parm7" >&2; exit 1; }

# Apply NBfix19 + 0BPh
parmed -O apt1_01_tleap_20261125-1200.parm7 -i apt1_01_parmed_20261125-1200.in 2>&1 | tee apt1_01_parmed_20261125-1200.log
[ -s "apt1_01_parmed_20261125-1200.parm7" ] || { echo "ERROR: ParmEd did not write apt1_01_parmed_20261125-1200.parm7" >&2; exit 1; }

echo "Topology: apt1_01_parmed_20261125-1200.parm7  Coordinates: apt1_01_tleap_20261125-1200.rst7"
