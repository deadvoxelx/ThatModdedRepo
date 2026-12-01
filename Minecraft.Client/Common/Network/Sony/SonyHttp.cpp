#include "stdafx.h"
#include "SonyHttp.h"


#ifdef __ORBIS__
#include "Orbis/Network/SonyHttp_Orbis.h"
SonyHttp_Orbis g_SonyHttp;

#elif defined __PSVITA__
#include "PSVita/Network/SonyHttp_Vita.h"
SonyHttp_Vita g_SonyHttp;

#endif



bool SonyHttp::init()
{
	return g_SonyHttp.init();
}

void SonyHttp::shutdown()
{
	g_SonyHttp.shutdown();
}

bool SonyHttp::getDataFromURL(const char* szURL, void** ppOutData, int* pDataSize)
{
	return g_SonyHttp.getDataFromURL(szURL, ppOutData, pDataSize);
}
