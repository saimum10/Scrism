#pragma once

// Resources live in a static library, so the linker would drop them unless they
// are registered explicitly. Safe to call more than once.
void scrismInitResources();
