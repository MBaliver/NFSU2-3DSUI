// The two city roads the retail game keeps behind construction fences in free roam: the
// freeway tunnel and a cross street. Their shape here feeds the GPS and traffic network
// (gps_add_open_roads) and the maps.
#pragma once
#include <3ds.h>
#include <stdbool.h>

typedef struct {
	float x, y, z;
	float half;    // half the road's width, m
	float in, out; // the two traffic lanes, metres right of the way a car drives
} OpenRoadPt;

// A run of points down the middle of the road. The first and last lie past the junction
// at each end, as the game's own routes do, and nobody is sent over them.
typedef struct {
	int num;     // its number in the route network, one the game leaves unused
	bool oneWay; // traffic runs only the way the points do
	u8 speed;    // traffic's speed, m/s
	const OpenRoadPt* pts;
	int count;
} OpenRoad;

enum {
	OPEN_ROAD_TUNNEL_SOUTH, // the tunnel's southbound side
	OPEN_ROAD_TUNNEL_NORTH, // and its northbound one
	OPEN_ROAD_TUNNEL_ROAD,  // the single road both become at the south end
	OPEN_ROAD_STREET,       // the cross street, west to east
	OPEN_ROAD_COUNT
};

const OpenRoad* open_road(int i);
