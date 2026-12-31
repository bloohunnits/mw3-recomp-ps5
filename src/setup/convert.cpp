// The converter inside the setup: XenonAnalyse finds the jump tables, XenonRecomp turns the program into C++ (both from hedge-dev/XenonRecomp, MIT,
// with yassinsolim/mw3-recomp's patch). Each was a program with a main of its own. GPL-3.0-or-later.
#include <exception>
#include <string>
int analyse_main(int, char**);
int recomp_main(int, char**);
// folder holds default.xex and MW3.toml; the code goes to folder/gen. "" or what went wrong.
std::string Convert(const std::string& folder, const std::string& context) {
  try {
    std::string name = "convert", xex = folder + "/default.xex", tables = folder + "/mw3_switch_tables.toml", config = folder + "/MW3.toml", header = context;
    char* a[] = {name.data(), xex.data(), tables.data(), nullptr}; if (analyse_main(3, a)) return "the jump tables could not be found";
    char* b[] = {name.data(), config.data(), header.data(), nullptr}; if (recomp_main(3, b)) return "the settings could not be read";
    return "";
  } catch (const std::exception& e) { return e.what(); }
}
