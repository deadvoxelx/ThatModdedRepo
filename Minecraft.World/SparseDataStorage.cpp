#include "stdafx.h"
#include "SparseDataStorage.h"

// Note: See header for an overview of this class

SparseDataStorage::SparseDataStorage()
{
	data = static_cast<unsigned char *>(malloc(TOTAL_BYTES));
	XMemSet(data, 0, TOTAL_BYTES);
}

SparseDataStorage::SparseDataStorage(bool isUpper)
{
	data = static_cast<unsigned char *>(malloc(TOTAL_BYTES));
	XMemSet(data, 0, TOTAL_BYTES);
}

SparseDataStorage::SparseDataStorage(SparseDataStorage *copyFrom)
{
	data = static_cast<unsigned char *>(malloc(TOTAL_BYTES));
	XMemCpy(data, copyFrom->data, TOTAL_BYTES);
}

SparseDataStorage::~SparseDataStorage()
{
	free(data);
	data = nullptr;
}

void SparseDataStorage::fillPlane(int y, int val)
{
	const int shift = ( y & 1 ) * 4;
	const int mask = 0xf0 >> shift;
	const unsigned char bits = static_cast<unsigned char>( ( val & 15 ) << shift );

	for( unsigned char *pucOut = data + ( y >> 1 ); pucOut < data + TOTAL_BYTES; pucOut += 64 )
	{
		*pucOut = static_cast<unsigned char>( ( *pucOut & mask ) | bits );
	}
}

void SparseDataStorage::setData(byteArray dataIn, unsigned int inOffset)
{
	XMemCpy(data, dataIn.data + inOffset, TOTAL_BYTES);
}

// Gets all data values into an array of length 16384. Destination data will have same order as original java game.
void SparseDataStorage::getData(byteArray retArray, unsigned int retOffset)
{
	XMemCpy(retArray.data + retOffset, data, TOTAL_BYTES);
}

// Get an individual data value
int SparseDataStorage::get(int x, int y, int z)
{
	return ( data[ getIndex( x, y, z ) ] >> ( ( y & 1 ) * 4 ) ) & 15;
}

// Set an individual data value
void SparseDataStorage::set(int x, int y, int z, int val)
{
	const int idx = getIndex( x, y, z );
	const int shift = ( y & 1 ) * 4;
	const int mask = 0xf0 >> shift;

	data[idx] = static_cast<unsigned char>( ( data[idx] & mask ) | ( ( val & 15 ) << shift ) );
}

// Sets a region of data values with the data at offset position in the array dataIn - external ordering compatible with java DataLayer
// Note - when data was extracted from the original data layers by LevelChunk::getBlocksAndData, y0 had to have even alignment and y1 - y0 also
// needed to be even as data was packed in nyblles in this dimension, and the code didn't make any attempt to unpack it. This behaviour is copied
// here for compatibility even though our source data isn't packed this way.
// Returns size of data copied.
int SparseDataStorage::setDataRegion(byteArray dataIn, int x0, int y0, int z0, int x1, int y1, int z1, int offset, tileUpdatedCallback callback, void *param, int yparam)
{
	const unsigned char *pucIn = &dataIn.data[offset];
	if( callback )
	{
		for( int x = x0; x < x1; x++ )
		{
			for( int z = z0; z < z1; z++ )
			{
				// Emulate how data was extracted from DataLayer... see comment above
				const int yy0 = y0 & 0xfffffffe;
				const int len = ( y1 - y0 ) / 2;
				for( int i = 0; i < len; i++ )
				{
					const int y = yy0 + ( i * 2 );

					int toSet = (*pucIn) & 15;
					if( get(x, y, z) != toSet )
					{
						set(x, y, z, toSet );
						callback(x, y, z, param, yparam);
					}
					toSet = ((*pucIn) >> 4 ) & 15;
					if( get(x, y + 1, z) != toSet )
					{
						set(x, y + 1, z, toSet );
						callback(x, y + 1, z, param, yparam);
					}
					pucIn++;
				}
			}
		}
	}
	else
	{
		for( int x = x0; x < x1; x++ )
		{
			for( int z = z0; z < z1; z++ )
			{
				// Emulate how data was extracted from DataLayer... see comment above
				const int yy0 = y0 & 0xfffffffe;
				const int len = ( y1 - y0 ) / 2;
				for( int i = 0; i < len; i++ )
				{
					const int y = yy0 + ( i * 2 );

					set(x, y, z, (*pucIn) & 15 );
					set(x, y + 1, z, ((*pucIn) >> 4 ) & 15 );
					pucIn++;
				}
			}
		}
	}
	const ptrdiff_t count = pucIn - &dataIn.data[offset];

	return static_cast<int>(count);
}

// Updates the data at offset position dataInOut with a region of data information - external ordering compatible with java DataLayer
// Note - when data was placed in the original data layers by LevelChunk::setBlocksAndData, y0 had to have even alignment and y1 - y0 also
// needed to be even as data was packed in nyblles in this dimension, and the code didn't make any attempt to unpack it. This behaviour is copied
// here for compatibility even though our source data isn't packed this way
// Returns size of data copied.
int SparseDataStorage::getDataRegion(byteArray dataInOut, int x0, int y0, int z0, int x1, int y1, int z1, int offset)
{
	unsigned char *pucOut = &dataInOut.data[offset];
	for( int x = x0; x < x1; x++ )
	{
		for( int z = z0; z < z1; z++ )
		{
			// Emulate how data was extracted from DataLayer... see comment above
			const int yy0 = y0 & 0xfffffffe;
			const int len = ( y1 - y0 ) / 2;
			for( int i = 0; i < len; i++ )
			{
				const int y = yy0 + ( i * 2 );

				*pucOut = get( x, y, z);
				*pucOut |= get( x, y + 1, z) << 4;
				pucOut++;
			}
		}
	}
	const ptrdiff_t count = pucOut - &dataInOut.data[offset];

	return static_cast<int>(count);
}

void SparseDataStorage::write(DataOutputStream *dos)
{
	unsigned char *buffer = static_cast<unsigned char *>(malloc(128 + 128 * PLANE_BYTES));
	unsigned char *planeIndices = buffer;
	unsigned char *planeData = buffer + 128;
	int planesUsed = 0;

	for( int y = 0; y < 128; y++ )
	{
		unsigned char *pucOut = planeData + planesUsed * PLANE_BYTES;
		bool all0 = true;

		for( int i = 0; i < PLANE_BYTES; i++ )
		{
			const int xz = i * 2;
			const int x = xz >> 4;
			const int z = xz & 15;
			pucOut[i] = static_cast<unsigned char>( get( x, y, z ) | ( get( x, y, z + 1 ) << 4 ) );
			if( pucOut[i] != 0 ) all0 = false;
		}

		if( all0 )
		{
			planeIndices[y] = ALL_0_INDEX;
		}
		else
		{
			planeIndices[y] = static_cast<unsigned char>(planesUsed);
			planesUsed++;
		}
	}

	dos->writeInt(planesUsed);
	byteArray wrapper(buffer, 128 + planesUsed * PLANE_BYTES);
	dos->write(wrapper);

	free(buffer);
}

void SparseDataStorage::read(DataInputStream *dis)
{
	int count = dis->readInt();
	if( ( count < 0 ) || ( count > 128 ) ) return;

	unsigned char *indicesAndData = static_cast<unsigned char *>(malloc(128 + count * PLANE_BYTES));
	byteArray wrapper(indicesAndData, 128 + count * PLANE_BYTES);
	dis->readFully(wrapper);

	const unsigned char *planeIndices = indicesAndData;
	const unsigned char *planeData = indicesAndData + 128;

	for( int y = 0; y < 128; y++ )
	{
		const unsigned char planeIndex = planeIndices[y];

		if( planeIndex < count )
		{
			const unsigned char *pucIn = planeData + planeIndex * PLANE_BYTES;
			for( int i = 0; i < PLANE_BYTES; i++ )
			{
				const int xz = i * 2;
				const int x = xz >> 4;
				const int z = xz & 15;
				set( x, y, z, pucIn[i] & 15 );
				set( x, y, z + 1, ( pucIn[i] >> 4 ) & 15 );
			}
		}
		else
		{
			fillPlane( y, 0 );
		}
	}

	free(indicesAndData);
}
