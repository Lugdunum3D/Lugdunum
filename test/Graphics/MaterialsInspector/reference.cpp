// Standalone numerical oracle for the offline inspector. No renderer required.
#include "../PbrColorReference.hpp"

#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>

int main(int argc, char** argv) {
    if (argc != 2) {
        return 1;
    }
    std::ofstream out(argv[1]);
    out.imbue(std::locale::classic());
    out << std::setprecision(std::numeric_limits<double>::max_digits10);
    out << "tenths,kind,index,source,stored,exposed,mapped,encoded,sdr,background6\n";
    for (int step = -60; step <= 60; ++step) {
        const double ev = step / 10.;
        const auto write = [&](const char* kind, int index, double source, const pbr::Channel& c) {
            out << step << ',' << kind << ',' << index << ',' << source << ',' << c.stored << ','
                << c.exposed << ',' << c.mapped << ',' << c.encoded << ',' << static_cast<int>(c.sdr)
                << ',' << static_cast<int>(pbr::compositeUnorm8(c, 6. / 255.)) << '\n';
        };
        for (int code = 0; code < 256; ++code) {
            write("unorm", code, code / 255., pbr::evaluateOutput(code / 255., ev));
        }
        int channel = 0;
        for (const auto& patch : pbr::chart) {
            for (double value : patch) {
                write("legacy", channel, value, pbr::evaluateLegacyPipeline(value, ev));
                write("ideal", channel, value, pbr::evaluateHdrPipeline(value, ev));
                ++channel;
            }
        }
        write("halfMax", 0, 65504., pbr::evaluateHdrPipeline(65504., ev));
    }
    out.close();
    return out ? 0 : 1;
}
