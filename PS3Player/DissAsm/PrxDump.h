#pragma once

// Prints every exported and imported library of a PRX (.prx / .sprx) with its NIDs.
//
// keyFilePath: only used when the file is a SELF.
bool DumpPrxNids(
	const char* prxPath,
	const char* keyFilePath);
