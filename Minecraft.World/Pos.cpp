#include "stdafx.h"

#include "Pos.h"



Pos::Pos()
{
	x = y = z = 0;
}

Pos::Pos(int x, int y, int z)
{
	this->x = x;
	this->y = y;
	this->z = z;
}

Pos::Pos(Pos *position)
{
	x = position->x;
	y = position->y;
	z = position->z;
}

//@Override
//public boolean equals(Object other)
bool Pos::equals(void *other)
{
	// TODO 4J Stu I cannot do a dynamic_cast from a void pointer
	// If I cast it to a Pos then do a dynamic_cast will it still return nullptr if it wasn't originally a Pos?
	if (!( dynamic_cast<Pos *>( static_cast<Pos *>(other) ) != nullptr ))
	{
		return false;
	}

	Pos *p = static_cast<Pos *>(other);
	return x == p->x && y == p->y && z == p->z;
}

//@Override
int Pos::hashCode()
{
	return x + (z << 8) + (y << 16);
}

Pos *Pos::offset(int x, int y, int z)
{
	return new Pos(this->x + x, this->y + y, this->z + z);
}

void Pos::set(int x, int y, int z)
{
	this->x = x;
	this->y = y;
	this->z = z;
}

void Pos::set(Pos *pos)
{
	x = pos->x;
	y = pos->y;
	z = pos->z;
}

double Pos::dist(int x, int y, int z)
{
	double dx = this->x - x;
	double dy = this->y - y;
	double dz = this->z - z;

	return sqrt( dx * dx + dy * dy + dz * dz);
}

double Pos::dist(Pos *pos)
{
	return dist(pos->x, pos->y, pos->z);
}

float Pos::distSqr(int x, int y, int z)
{
	float dx = this->x - x;
	float dy = this->y - y;
	float dz = this->z - z;
	return dx * dx + dy * dy + dz * dz;
}

float Pos::distSqr(Pos *pos)
{
	return distSqr(pos->x, pos->y, pos->z);
}
