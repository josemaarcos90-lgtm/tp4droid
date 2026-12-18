#pragma once
// TP4Droid's version, in one place: the Android build reads these two lines as well
// (android/app/build.gradle), and a race over the network needs the same code on both devices
// (src/netplay.c). Raise the code with every release.
#define TG_APP_VERSION "1.1.0"
#define TG_APP_VERSION_CODE 6
