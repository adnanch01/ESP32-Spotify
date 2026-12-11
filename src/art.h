#pragma once
#include <Arduino.h>

namespace Art {
// Downloads a JPEG and draws it centred in the art area. Returns false on failure.
bool draw(const String& url);
}
