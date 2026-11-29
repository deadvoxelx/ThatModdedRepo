#include "RubyFloatingIslandLevelSource.h"
#include "net.minecraft.world.level.levelgen.feature.h"
#include "HeavyTile.h"
#include "Level.h"
#include "LevelChunk.h"
#include "PerlinNoise.h"
#include "Random.h"
#include "Tile.h"
#include <cstring>

RubyFloatingIslandLevelSource::RubyFloatingIslandLevelSource(Level *level, int64_t seed, int xzSize, int stoneId, int surfaceId, int fillerId)
{
	m_level = level;

	m_XZSize = xzSize > 0 ? xzSize : LEVEL_MAX_WIDTH;

	m_stoneId = stoneId;
	m_surfaceId = surfaceId;
	m_fillerId = fillerId;

	m_random = new Random(seed);
	m_pprandom = new Random(seed);
	m_lperlinNoise1 = new PerlinNoise(m_random, 16);
	m_perlinNoise1 = new PerlinNoise(m_random, 8);
}

RubyFloatingIslandLevelSource::~RubyFloatingIslandLevelSource()
{
	delete m_random;
	delete m_pprandom;
	delete m_lperlinNoise1;
	delete m_perlinNoise1;
}

void RubyFloatingIslandLevelSource::prepareHeights(int xOffs, int zOffs, byteArray blocks, unsigned short *tiles)
{
	doubleArray buffer;

	const int xChunks = 16 / CHUNK_WIDTH;

	const int xSize = xChunks + 1;
	const int ySize = Level::genDepth / CHUNK_HEIGHT + 1;
	const int zSize = xChunks + 1;
	buffer = getHeights(buffer, xOffs * xChunks, 0, zOffs * xChunks, xSize, ySize, zSize);

	for (int xc = 0; xc < xChunks; xc++)
	{
		for (int zc = 0; zc < xChunks; zc++)
		{
			for (int yc = 0; yc < Level::genDepth / CHUNK_HEIGHT; yc++)
			{
				const double yStep = 1 / (double) CHUNK_HEIGHT;
				double s0 = buffer[((xc + 0) * zSize + (zc + 0)) * ySize + (yc + 0)];
				double s1 = buffer[((xc + 0) * zSize + (zc + 1)) * ySize + (yc + 0)];
				double s2 = buffer[((xc + 1) * zSize + (zc + 0)) * ySize + (yc + 0)];
				double s3 = buffer[((xc + 1) * zSize + (zc + 1)) * ySize + (yc + 0)];

				double s0a = (buffer[((xc + 0) * zSize + (zc + 0)) * ySize + (yc + 1)] - s0) * yStep;
				double s1a = (buffer[((xc + 0) * zSize + (zc + 1)) * ySize + (yc + 1)] - s1) * yStep;
				double s2a = (buffer[((xc + 1) * zSize + (zc + 0)) * ySize + (yc + 1)] - s2) * yStep;
				double s3a = (buffer[((xc + 1) * zSize + (zc + 1)) * ySize + (yc + 1)] - s3) * yStep;

				for (int y = 0; y < CHUNK_HEIGHT; y++)
				{
					const double xStep = 1 / (double) CHUNK_WIDTH;

					double _s0 = s0;
					double _s1 = s1;
					const double _s0a = (s2 - s0) * xStep;
					const double _s1a = (s3 - s1) * xStep;

					for (int x = 0; x < CHUNK_WIDTH; x++)
					{
						int offs = (x + xc * CHUNK_WIDTH) << Level::genDepthBitsPlusFour | (0 + zc * CHUNK_WIDTH) << Level::genDepthBits | (yc * CHUNK_HEIGHT + y);
						const int step = 1 << Level::genDepthBits;
						const double zStep = 1 / (double) CHUNK_WIDTH;

						double val = _s0;
						double vala = (_s1 - _s0) * zStep;

						for (int z = 0; z < CHUNK_WIDTH; z++)
						{
							placeTile(blocks, tiles, offs, val > 0 ? m_stoneId : 0);

							offs += step;
							val += vala;
						}

						_s0 += _s0a;
						_s1 += _s1a;
					}

					s0 += s0a;
					s1 += s1a;
					s2 += s2a;
					s3 += s3a;
				}
			}
		}
	}

	delete [] buffer.data;
}

void RubyFloatingIslandLevelSource::buildSurfaces(int xOffs, int zOffs, byteArray blocks, unsigned short *tiles)
{
	for (int x = 0; x < 16; x++)
	{
		for (int z = 0; z < 16; z++)
		{
			int run = -1;
			const int runDepth = (int) (3.0 + m_random->nextDouble() * 0.25);

			int top = m_surfaceId;
			int material = m_fillerId;
			const int base = m_stoneId;

			for (int y = Level::genDepthMinusOne; y >= 0; y--)
			{
				const int offs = (z * 16 + x) * Level::genDepth + y;

				const int old = tiles[offs];

				if (old == 0)
				{
					run = -1;
				}
				else if (old == m_stoneId)
				{
					if (run == -1)
					{
						if (runDepth <= 0)
						{
							top = 0;
							material = base;
						}

						run = runDepth;
						placeTile(blocks, tiles, offs, top);
					}
					else if (run > 0)
					{
						run--;
						placeTile(blocks, tiles, offs, material);
					}
				}
			}
		}
	}
}

doubleArray RubyFloatingIslandLevelSource::getHeights(doubleArray buffer, int x, int y, int z, int xSize, int ySize, int zSize)
{
	if (buffer.data == nullptr)
	{
		buffer = doubleArray(xSize * ySize * zSize);
	}

	const double s = 1 * 1368.824;
	const double hs = 1 * 684.412;

	doubleArray pnr, ar, br;

	pnr = m_perlinNoise1->getRegion(pnr, x, y, z, xSize, ySize, zSize, s / 80.0, hs / 160.0, s / 80.0);
	ar = m_lperlinNoise1->getRegion(ar, x, y, z, xSize, ySize, zSize, s, hs, s);
	br = m_lperlinNoise1->getRegion(br, x, y, z, xSize, ySize, zSize, s, hs, s);

	int p = 0;

	for (int xx = 0; xx < xSize; xx++)
	{
		for (int zz = 0; zz < zSize; zz++)
		{
			for (int yy = 0; yy < ySize; yy++)
			{
				const double bb = ar[p] / 512.0;
				const double cc = br[p] / 512.0;

				const double v = (pnr[p] / 10.0 + 1.0) / 2.0;

				double val;
				if (v < 0) val = bb;
				else if (v > 1) val = cc;
				else val = bb + (cc - bb) * v;

				val -= 8.0;

				if (yy > 1)
				{
					const double slide = (yy - 1) / 31.0f;
					val = val * (1 - slide) + -30 * slide;
				}
				if (yy < 8)
				{
					const double slide = (8 - yy) / (8 - 1.0f);
					val = val * (1 - slide) + -30 * slide;
				}

				buffer[p] = val;
				p++;
			}
		}
	}

	delete [] pnr.data;
	delete [] ar.data;
	delete [] br.data;

	return buffer;
}

LevelChunk *RubyFloatingIslandLevelSource::create(int x, int z)
{
	return getChunk(x, z);
}

LevelChunk *RubyFloatingIslandLevelSource::getChunk(int xOffs, int zOffs)
{
	m_random->setSeed(xOffs * 341873128712l + zOffs * 132897987541l);

	const unsigned int blocksSize = Level::genDepth * 16 * 16;
	byte *tileData = new byte[blocksSize];
	memset(tileData, 0, blocksSize);
	byteArray blocks = byteArray(tileData, blocksSize);

	unsigned short *tiles = new unsigned short[blocksSize];
	memset(tiles, 0, blocksSize * sizeof(unsigned short));

	prepareHeights(xOffs, zOffs, blocks, tiles);
	buildSurfaces(xOffs, zOffs, blocks, tiles);

	LevelChunk *levelChunk = new LevelChunk(m_level, blocks, xOffs, zOffs);
	delete [] tileData;

	levelChunk->setBlockData16(tiles, blocksSize);
	delete [] tiles;

	levelChunk->recalcHeightmap();

	return levelChunk;
}

bool RubyFloatingIslandLevelSource::hasChunk(int x, int y)
{
	return true;
}

void RubyFloatingIslandLevelSource::postProcess(ChunkSource *parent, int xt, int zt)
{
	HeavyTile::instaFall = true;

	const int xo = xt * 16;
	const int zo = zt * 16;

	m_pprandom->setSeed(m_level->getSeed());
	int64_t xScale = m_pprandom->nextLong() / 2 * 2 + 1;
	int64_t zScale = m_pprandom->nextLong() / 2 * 2 + 1;
	m_pprandom->setSeed(((xt * xScale) + (zt * zScale)) ^ m_level->getSeed());

	if (Biome *biome = m_level->getBiome(xo + 16, zo + 16))
	{
		biome->decorate(m_level, m_pprandom, xo, zo);
	}

	if (m_pprandom->nextInt(4) == 0)
	{
		const int x = xo + m_pprandom->nextInt(16) + 8;
		const int y = m_pprandom->nextInt(Level::genDepth);
		const int z = zo + m_pprandom->nextInt(16) + 8;

		LakeFeature calmWater(Tile::calmWater_Id);
		calmWater.place(m_level, m_pprandom, x, y, z);
	}

	const int sx = xo + 8;
	const int sz = zo + 8;
	for (int x = 0; x < 16; x++)
	{
		for (int z = 0; z < 16; z++)
		{
			const int y = m_level->getTopRainBlock(sx + x, sz + z);

			if (m_level->shouldFreezeIgnoreNeighbors(sx + x, y - 1, sz + z))
			{
				m_level->setTileAndData(sx + x, y - 1, sz + z, Tile::ice_Id, 0, Tile::UPDATE_CLIENTS);
			}
			if (m_level->shouldSnow(sx + x, y, sz + z))
			{
				m_level->setTileAndData(sx + x, y, sz + z, Tile::topSnow_Id, 0, Tile::UPDATE_CLIENTS);
			}
		}
	}

	HeavyTile::instaFall = false;
}

bool RubyFloatingIslandLevelSource::save(bool force, ProgressListener *progressListener)
{
	return true;
}

bool RubyFloatingIslandLevelSource::tick()
{
	return false;
}

bool RubyFloatingIslandLevelSource::shouldSave()
{
	return true;
}

wstring RubyFloatingIslandLevelSource::gatherStats()
{
	return L"RubyFloatingIslandLevelSource";
}

vector<Biome::MobSpawnerData *> *RubyFloatingIslandLevelSource::getMobsAt(MobCategory *mobCategory, int x, int y, int z)
{
	Biome *biome = m_level->getBiome(x, z);
	if (biome == nullptr) return nullptr;

	return biome->getMobs(mobCategory);
}

TilePos *RubyFloatingIslandLevelSource::findNearestMapFeature(Level *level, const wstring& featureName, int x, int y, int z)
{
	return nullptr;
}

void RubyFloatingIslandLevelSource::recreateLogicStructuresForChunk(int chunkX, int chunkZ)
{
}
