#pragma once
#include "panel.h"

// Explicit offline mode. Indices and controls refer only to this fixture.
void demo_load(catalog_t *cat);
void demo_device(int index, spec_t *spec);
void demo_change(int index, int property, double value);
