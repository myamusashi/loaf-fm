#pragma once

namespace loaf::terminal {

    // Registers a libpng-backed PNG decoder with libghostty-vt once at startup (for Kitty Graphics).
    // Must be called on the main thread before any CGhosttyTerminal is created.
    void registerGhosttyPngDecoder();

} // namespace loaf::terminal
