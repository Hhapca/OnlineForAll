#pragma once

/** A header of the host engine to be read first, for instance the one that defines what OFA_API stands for. */
#ifdef OFA_CONFIG_HEADER
#include OFA_CONFIG_HEADER
#endif

/** Symbol visibility. A host build system may define OFA_API before including any header. */
#ifndef OFA_API
#define OFA_API
#endif

#define OFA_VERSION_MAJOR 0
#define OFA_VERSION_MINOR 1
#define OFA_VERSION_PATCH 0
#define OFA_VERSION_STRING "0.1.0"
