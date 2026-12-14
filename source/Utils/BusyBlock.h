#pragma once
#include "exports.h"

class BusyBlock
{
public:
	UTILS_API BusyBlock();
	UTILS_API ~BusyBlock();
};

#define BUSY_BLOCK BusyBlock __busyBlock;
