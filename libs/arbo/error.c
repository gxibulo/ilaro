#include "arbo/arbo.h"
#include "bazo/error/error.h"

const char *arbo_strerror(int err)
{
	if (err == ARBO_EDATA)
		return "Invalid data";
	return bazo_strerror(err);
}
