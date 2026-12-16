// iostream implementation for FreeRTOS
//
// This file is kept for potential future use, but the actual initialization
// is now handled in the header file (iostream) via static ios_base::Init __ioinit.
//
// The static instance in the header ensures that each translation unit that
// includes <iostream> gets its own ios_base::Init instance. The constructor
// is idempotent, so multiple instances are safe and ensure proper initialization
// of standard stream objects (cout, cerr, clog, cin).
//
// Copyright (C) 2024

#ifdef __HCRTOS__
// This file is intentionally minimal. The ios_base::Init instance is now
// defined in the header file to match libstdc++ standard behavior.
#endif // __HCRTOS__

