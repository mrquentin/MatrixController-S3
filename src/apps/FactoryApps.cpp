#include "apps/FactoryApps.h"

// apps/factory/*.tar, by embed-apps.py before every firmware build. The simulator puts apps/ as it is now there
#include "factory/FactoryPackages.h"

const FactoryApp* const FactoryApps::All = packages;
