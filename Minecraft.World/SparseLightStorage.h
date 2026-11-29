#pragma once
#include "xmcore.h"

class SparseLightStorage
{
private:
	unsigned char	*data;

	static const int ALL_0_INDEX = 128;
	static const int ALL_15_INDEX = 129;
	static const int PLANE_BYTES = 128;
	static const int TOTAL_BYTES = 128 * PLANE_BYTES;

	inline int getIndex(int x, int y, int z) const { return ( x << 10 ) | ( z << 6 ) | ( y >> 1 ); }
	void fillPlane(int y, int val);
public:
    SparseLightStorage(bool sky);
	SparseLightStorage(bool sky, bool isUpper);
	SparseLightStorage(SparseLightStorage *copyFrom);		// ctor with deep copy
	~SparseLightStorage();

	void setData(byteArray dataIn, unsigned int inOffset);		// Set all lighting values from a data array of length 16384 (128 x 16 x 16 x 0.5).
	void getData(byteArray retArray, unsigned int retOffset);	// Gets all lighting values into an array of length 16384.
    int  get(int x, int y, int z);
    void set(int x, int y, int z, int val);
	void setAllBright();
	int  setDataRegion(byteArray dataIn, int x0, int y0, int z0, int x1, int y1, int z1, int offset);		// Sets a region of lighting values with the data at offset position in the array dataIn - external ordering compatible with java DataLayer
	int  getDataRegion(byteArray dataInOut, int x0, int y0, int z0, int x1, int y1, int z1, int offset);	// Updates the data at offset position dataInOut with a region of lighting information - external ordering compatible with java DataLayer

	void write(DataOutputStream *dos);
	void read(DataInputStream *dis);
};
