#pragma once
// The orders a ship has been given: one helm order and one order per propulsion unit (each
// main engine, azimuth drive and tunnel thruster it has). Whoever drives (keyboard, on-screen
// controls, autopilot) writes here and nowhere else, so any of them can take over from the
// others where they left off. World::step() turns the orders into engine, steering gear and
// thruster commands at the start of every fixed step. Pure C++, deterministic.

#include <vector>

namespace marisim::physics {

struct HullBody;

struct PropulsionUnit {
	enum Type { ENGINE, POD, TUNNEL };
	Type type = ENGINE;
	// ENGINE: -1 port shaft, +1 starboard shaft, 0 the only one. POD, TUNNEL: index in
	// HullBody::thrusters.
	int index = 0;
	// -1..1. ENGINE and POD: + ahead. TUNNEL: + pushes that end of the ship to starboard.
	double order = 0.0;
};

struct ShipOrders {
	double helm = 0.0; // -1 hard to port .. 1 hard to starboard
	std::vector<PropulsionUnit> units; // empty: the body takes no orders
};

// How far pods turn at full helm.
constexpr double POD_HELM_ANGLE = 45.0 * 3.14159265358979323846 / 180.0; // rad

// (Re)lists the units of `b` from its propulsion and thrusters; units it already had keep
// their orders. Call after changing either.
void list_units(HullBody &b);

void order_helm(HullBody &b, double helm);
void order_unit(HullBody &b, int unit, double order);
// Every engine and pod at once.
void order_ahead(HullBody &b, double order);
// Every tunnel thruster so that the bow swings to starboard (+) or port: a stern thruster
// pushes the other way from a bow thruster.
void order_turn(HullBody &b, double order);
// Everything stopped, helm midships.
void order_stop(HullBody &b);

// Steps for keys, relative to the orders in force, so engines that are split stay split.
// side: -1 the port units, +1 the starboard ones, 0 all of them.
void nudge_ahead(HullBody &b, double step, int side = 0);
void nudge_turn(HullBody &b, double step);
void nudge_helm(HullBody &b, double step);

// -1 port, +1 starboard, 0 on the centreline.
int unit_side(const HullBody &b, const PropulsionUnit &u);
// A thruster forward of midship.
bool unit_at_bow(const HullBody &b, const PropulsionUnit &u);

// Orders -> commands (rpm, rudder, thruster targets). World::step() calls it.
void apply_orders(HullBody &b);

} // namespace marisim::physics
