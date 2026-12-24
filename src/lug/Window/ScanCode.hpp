#pragma once

#include <lug/Window/Keyboard.hpp>

namespace lug {
namespace Window {
namespace priv {

// Both Win32 make codes and XKB key names group these positions by row.
inline Keyboard::ScanCode scanCodeAt(unsigned row, unsigned column) {
    using Scan = Keyboard::ScanCode;
    static constexpr Scan rows[][10] = {
        {Scan::Num1, Scan::Num2, Scan::Num3, Scan::Num4, Scan::Num5, Scan::Num6, Scan::Num7, Scan::Num8, Scan::Num9, Scan::Num0},
        {Scan::Q, Scan::W, Scan::E, Scan::R, Scan::T, Scan::Y, Scan::U, Scan::I, Scan::O, Scan::P},
        {Scan::A, Scan::S, Scan::D, Scan::F, Scan::G, Scan::H, Scan::J, Scan::K, Scan::L},
        {Scan::Z, Scan::X, Scan::C, Scan::V, Scan::B, Scan::N, Scan::M}
    };
    return row < 4 && column < 10 ? rows[row][column] : Scan::Unknown;
}

// Set 1 make codes used in Win32 keyboard messages. Exclude extended keys.
inline Keyboard::ScanCode scanCodeFromSet1(unsigned scan, bool extended) {
    if (!extended) {
        static constexpr unsigned rowStarts[] = {0x02, 0x10, 0x1e, 0x2c};
        for (unsigned row = 0; row < 4; ++row) {
            if (scan >= rowStarts[row] && scan < rowStarts[row] + 10) {
                return scanCodeAt(row, scan - rowStarts[row]);
            }
        }
    }
    return Keyboard::ScanCode::Unknown;
}

} // priv
} // Window
} // lug
