#include "orders.h"

#include "world.h"

#include <algorithm>
#include <cmath>

namespace marisim::physics {

namespace {

// Key steps are decimal fractions: keep the sums on them, so stepping back reaches exactly 0.
double stepped(double order, double step) {
	return std::clamp(std::round((order + step) * 1000.0) / 1000.0, -1.0, 1.0);
}

bool is_main(const PropulsionUnit &u) {
	return u.type != PropulsionUnit::TUNNEL;
}

} // namespace

void list_units(HullBody &b) {
	std::vector<PropulsionUnit> units;
	const auto add = [&](PropulsionUnit::Type type, int index) {
		PropulsionUnit u;
		u.type = type;
		u.index = index;
		for (const PropulsionUnit &old : b.orders.units) {
			if (old.type == type && old.index == index) {
				u.order = old.order;
			}
		}
		units.push_back(u);
	};
	if (b.propulsion.enabled && b.propulsion.max_rpm > 0.0) {
		if (b.propulsion.shaft_offset > 0.0) {
			add(PropulsionUnit::ENGINE, -1);
			add(PropulsionUnit::ENGINE, 1);
		} else {
			add(PropulsionUnit::ENGINE, 0);
		}
	}
	for (size_t i = 0; i < b.thrusters.size(); ++i) {
		add(b.thrusters[i].type == Thruster::AZIMUTH ? PropulsionUnit::POD : PropulsionUnit::TUNNEL, int(i));
	}
	b.orders.units = units;
}

int unit_side(const HullBody &b, const PropulsionUnit &u) {
	if (u.type == PropulsionUnit::ENGINE) {
		return u.index;
	}
	const double x = b.thrusters[u.index].position_hull.x;
	return x < -0.01 ? -1 : (x > 0.01 ? 1 : 0);
}

bool unit_at_bow(const HullBody &b, const PropulsionUnit &u) {
	return u.type != PropulsionUnit::ENGINE && b.thrusters[u.index].position_hull.z < 0.0;
}

void order_helm(HullBody &b, double helm) {
	b.orders.helm = std::clamp(helm, -1.0, 1.0);
}

void order_unit(HullBody &b, int unit, double order) {
	b.orders.units[unit].order = std::clamp(order, -1.0, 1.0);
}

void order_ahead(HullBody &b, double order) {
	for (PropulsionUnit &u : b.orders.units) {
		if (is_main(u)) {
			u.order = std::clamp(order, -1.0, 1.0);
		}
	}
}

void order_turn(HullBody &b, double order) {
	for (PropulsionUnit &u : b.orders.units) {
		if (u.type == PropulsionUnit::TUNNEL) {
			u.order = std::clamp(unit_at_bow(b, u) ? order : -order, -1.0, 1.0);
		}
	}
}

void order_stop(HullBody &b) {
	b.orders.helm = 0.0;
	for (PropulsionUnit &u : b.orders.units) {
		u.order = 0.0;
	}
}

void nudge_ahead(HullBody &b, double step, int side) {
	for (PropulsionUnit &u : b.orders.units) {
		if (is_main(u) && (side == 0 || unit_side(b, u) == side)) {
			u.order = stepped(u.order, step);
		}
	}
}

void nudge_turn(HullBody &b, double step) {
	for (PropulsionUnit &u : b.orders.units) {
		if (u.type == PropulsionUnit::TUNNEL) {
			u.order = stepped(u.order, unit_at_bow(b, u) ? step : -step);
		}
	}
}

void nudge_helm(HullBody &b, double step) {
	b.orders.helm = stepped(b.orders.helm, step);
}

void apply_orders(HullBody &b) {
	if (b.orders.units.empty()) {
		return;
	}
	Propulsion &p = b.propulsion;
	p.rudder_target = b.orders.helm * p.max_rudder;
	for (const PropulsionUnit &u : b.orders.units) {
		switch (u.type) {
			case PropulsionUnit::ENGINE:
				if (u.index == 0) {
					p.rpm_target = u.order * p.max_rpm;
				} else {
					(u.index < 0 ? p.rpm_port_target : p.rpm_stbd_target) = u.order * p.max_rpm;
				}
				break;
			case PropulsionUnit::POD:
				// Thrust to port at the stern swings the bow to starboard; at the bow it's the
				// other way round.
				b.thrusters[u.index].command = u.order;
				b.thrusters[u.index].angle_target = (unit_at_bow(b, u) ? 1.0 : -1.0) * b.orders.helm * POD_HELM_ANGLE;
				break;
			case PropulsionUnit::TUNNEL:
				b.thrusters[u.index].command = u.order;
				break;
		}
	}
	if (p.shaft_offset > 0.0) {
		p.rpm_target = 0.5 * (p.rpm_port_target + p.rpm_stbd_target);
	}
}

} // namespace marisim::physics
