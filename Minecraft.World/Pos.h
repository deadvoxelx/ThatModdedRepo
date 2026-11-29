#pragma once

class Pos
{
public:
	int x;
	int y;
	int z;

	Pos();

	Pos(int x, int y, int z);

	Pos(Pos *position);

	//@Override
	//public boolean equals(Object other)
	bool equals(void *other);

	int hashCode();
	Pos *offset(int x, int y, int z);
	void set(int x, int y, int z);
	void set(Pos *pos);

	double dist(int x, int y, int z);
	double dist(Pos *pos);
	float distSqr(int x, int y, int z);
	float distSqr(Pos *pos);
};
