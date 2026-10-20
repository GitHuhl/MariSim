#include "sky.h"

#include "cie.h"

#include <array> // PragueSkyModel.h uses std::array without including it

#include "../../thirdparty/pragueskymodel/PragueSkyModel.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <thread>

namespace marisim::sky {

namespace {

constexpr double SUN_ANGULAR_RADIUS = 0.004654793; // rad, as the model
constexpr double NIGHT_LUMINANCE = 0.002 / 683.0; // moonless clear sky, ~2 mcd/m^2 (in Y units)
constexpr double TWILIGHT_FADE = 0.026; // rad: below the model's range the sky fades ~e-fold per 1.5 degrees

// XYZ -> linear sRGB (D65).
Rgb xyz_to_rgb(double x, double y, double z) {
	return { 3.2404542 * x - 1.5371385 * y - 0.4985314 * z, -0.9692660 * x + 1.8760108 * y + 0.0415560 * z,
		0.0556434 * x - 0.2040259 * y + 1.0572252 * z };
}

// World (x east, y up, z south) -> model (x east, y north, z up).
PragueSkyModel::Vector3 to_model(double dx, double dy, double dz) {
	return PragueSkyModel::Vector3(dx, -dz, dy);
}

double model_azimuth(double compass) {
	// Compass bearing (north = 0, east = pi/2) -> angle from the model's x (east) toward y (north).
	return std::atan2(std::cos(compass), std::sin(compass));
}

void add(Rgb &a, const Rgb &b, double w) {
	a.r += b.r * w;
	a.g += b.g * w;
	a.b += b.b * w;
}

} // namespace

Sky::Sky() = default;
Sky::~Sky() = default;

bool Sky::load(const std::string &path, std::string &error) {
	model.reset();
	channel_rgb.clear();
	try {
		auto m = std::make_unique<PragueSkyModel>();
		m->initialize(path);
		const PragueSkyModel::AvailableData a = m->getAvailableData();
		avail.visibility_min = a.visibilityMin;
		avail.visibility_max = a.visibilityMax;
		avail.albedo_min = a.albedoMin;
		avail.albedo_max = a.albedoMax;
		avail.elevation_min = a.elevationMin * M_PI / 180.0; // the dataset reports degrees
		avail.elevation_max = a.elevationMax * M_PI / 180.0;
		avail.channels = a.channels;
		avail.channel_start = a.channelStart;
		avail.channel_width = a.channelWidth;
		model = std::move(m);
	} catch (const std::exception &e) {
		error = std::string("Prague sky model: ") + e.what();
		return false;
	} catch (...) {
		error = "Prague sky model: unknown error reading the dataset";
		return false;
	}
	// Each channel is a band [start + i w, start + (i + 1) w) of constant spectral radiance:
	// integrate the colour matching functions over it.
	for (int c = 0; c < avail.channels; ++c) {
		const double lo = avail.channel_start + c * avail.channel_width, hi = lo + avail.channel_width;
		double x = 0.0, y = 0.0, z = 0.0;
		for (int k = 0; k < CIE_COUNT; ++k) {
			const double l = CIE_START + k * CIE_STEP;
			if (l >= lo && l < hi) {
				x += CIE_XYZ[k][0] * CIE_STEP;
				y += CIE_XYZ[k][1] * CIE_STEP;
				z += CIE_XYZ[k][2] * CIE_STEP;
			}
		}
		channel_rgb.push_back(xyz_to_rgb(x, y, z));
	}
	return true;
}

double Sky::night_fade(double elevation) const {
	return elevation >= avail.elevation_min ? 1.0 : std::exp((elevation - avail.elevation_min) / TWILIGHT_FADE);
}

Rgb Sky::radiance(const Conditions &c, double dx, double dy, double dz) const {
	Rgb out;
	if (!model) {
		return out;
	}
	const double len = std::sqrt(dx * dx + dy * dy + dz * dz);
	if (len <= 0.0) {
		return out;
	}
	const double elevation = std::clamp(c.sun_elevation, avail.elevation_min, avail.elevation_max);
	const double fade = night_fade(c.sun_elevation);
	// The model is for the sky above the horizon: look along the horizon at most.
	const double y = std::max(dy / len, 1e-4);
	const PragueSkyModel::Parameters p = model->computeParameters(PragueSkyModel::Vector3(0.0, 0.0, 0.0), to_model(dx / len, y, dz / len),
			elevation, model_azimuth(c.sun_azimuth), std::clamp(c.visibility, avail.visibility_min, avail.visibility_max),
			std::clamp(c.albedo, avail.albedo_min, avail.albedo_max));
	for (int ch = 0; ch < avail.channels; ++ch) {
		const double l = model->skyRadiance(p, avail.channel_start + (ch + 0.5) * avail.channel_width);
		if (std::isfinite(l) && l > 0.0) {
			add(out, channel_rgb[ch], l);
		}
	}
	const Rgb night = xyz_to_rgb(0.85 * NIGHT_LUMINANCE, NIGHT_LUMINANCE, 1.6 * NIGHT_LUMINANCE); // bluish
	out.r = out.r * fade + night.r;
	out.g = out.g * fade + night.g;
	out.b = out.b * fade + night.b;
	return out;
}

Rgb Sky::sun_disc(const Conditions &c) const {
	Rgb out;
	if (!model || c.sun_elevation < -SUN_ANGULAR_RADIUS) {
		return out;
	}
	const double ce = std::cos(c.sun_elevation);
	// Direction to the sun in the model frame: azimuth from x (east) toward y (north).
	const double az = model_azimuth(c.sun_azimuth);
	const PragueSkyModel::Vector3 dir(std::cos(az) * ce, std::sin(az) * ce, std::sin(c.sun_elevation));
	const PragueSkyModel::Parameters p = model->computeParameters(PragueSkyModel::Vector3(0.0, 0.0, 0.0), dir,
			std::clamp(c.sun_elevation, avail.elevation_min, avail.elevation_max), az,
			std::clamp(c.visibility, avail.visibility_min, avail.visibility_max), std::clamp(c.albedo, avail.albedo_min, avail.albedo_max));
	// The solar spectrum is tabulated per nanometre: integrate at the CIE table's 5 nm.
	double x = 0.0, y = 0.0, z = 0.0;
	for (int k = 0; k < CIE_COUNT; ++k) {
		const double l = model->sunRadiance(p, CIE_START + k * CIE_STEP);
		if (std::isfinite(l) && l > 0.0) {
			x += CIE_XYZ[k][0] * l * CIE_STEP;
			y += CIE_XYZ[k][1] * l * CIE_STEP;
			z += CIE_XYZ[k][2] * l * CIE_STEP;
		}
	}
	return xyz_to_rgb(x, y, z);
}

Bake Sky::bake(const Conditions &c, int width, int threads) const {
	Bake b;
	if (!model || width < 8) {
		return b;
	}
	b.width = width;
	b.height = width / 2;
	b.sun_elevation = c.sun_elevation;
	b.rgb.assign(size_t(b.width) * b.height * 3, 0.0f);
	const int horizon_row = b.height / 2; // rows [0, horizon_row) are above the horizon
	// Upper hemisphere, split by rows across threads.
	const int n = threads > 0 ? threads : std::max(1u, std::thread::hardware_concurrency());
	auto rows = [&](int first, int step) {
		for (int j = first; j < horizon_row; j += step) {
			const double theta = (j + 0.5) / b.height * M_PI;
			for (int i = 0; i < b.width; ++i) {
				const double phi = (i + 0.5) / b.width * 2.0 * M_PI;
				const Rgb l = radiance(c, std::sin(theta) * std::sin(phi), std::cos(theta), std::sin(theta) * std::cos(phi));
				float *o = &b.rgb[(size_t(j) * b.width + i) * 3];
				o[0] = float(std::max(0.0, l.r));
				o[1] = float(std::max(0.0, l.g));
				o[2] = float(std::max(0.0, l.b));
			}
		}
	};
	{
		std::vector<std::thread> pool;
		for (int t = 1; t < n; ++t) {
			pool.emplace_back(rows, t, n);
		}
		rows(0, n);
		for (std::thread &t : pool) {
			t.join();
		}
	}

	// Integrals over the upper hemisphere (texel solid angle sin(theta) dtheta dphi).
	const double dth = M_PI / b.height, dph = 2.0 * M_PI / b.width;
	double horizon_w = 0.0;
	for (int j = 0; j < horizon_row; ++j) {
		const double theta = (j + 0.5) * dth;
		const double w = std::sin(theta) * dth * dph * std::cos(theta);
		const bool near_horizon = theta > M_PI / 2.0 - std::max(3.0 * M_PI / 180.0, dth); // at least the last row
		for (int i = 0; i < b.width; ++i) {
			const float *o = &b.rgb[(size_t(j) * b.width + i) * 3];
			const Rgb l{ o[0], o[1], o[2] };
			add(b.sky_irradiance, l, w);
			if (near_horizon) {
				add(b.horizon, l, 1.0);
				horizon_w += 1.0;
			}
			if (j == 0) {
				add(b.zenith, l, 1.0 / b.width);
			}
		}
	}
	if (horizon_w > 0.0) {
		b.horizon.r /= horizon_w;
		b.horizon.g /= horizon_w;
		b.horizon.b /= horizon_w;
	}

	b.sun_radiance = sun_disc(c);
	const double disc = M_PI * SUN_ANGULAR_RADIUS * SUN_ANGULAR_RADIUS; // solid angle
	b.sun_irradiance = { b.sun_radiance.r * disc, b.sun_radiance.g * disc, b.sun_radiance.b * disc };

	// Below the horizon: the sea/ground lit by sun and sky, seen from above, faded in from the
	// horizon colour over half a degree.
	const double sun_up = std::max(0.0, std::sin(c.sun_elevation));
	const double k = std::clamp(c.albedo, 0.0, 1.0) / M_PI;
	const Rgb ground{ k * (b.sky_irradiance.r + b.sun_irradiance.r * sun_up), k * (b.sky_irradiance.g + b.sun_irradiance.g * sun_up),
		k * (b.sky_irradiance.b + b.sun_irradiance.b * sun_up) };
	for (int j = horizon_row; j < b.height; ++j) {
		const double below = (j + 0.5) * dth - M_PI / 2.0;
		const double t = std::clamp(below / (0.5 * M_PI / 180.0), 0.0, 1.0);
		const float *h = &b.rgb[(size_t(horizon_row - 1) * b.width) * 3];
		for (int i = 0; i < b.width; ++i) {
			float *o = &b.rgb[(size_t(j) * b.width + i) * 3];
			o[0] = float(h[i * 3 + 0] * (1.0 - t) + ground.r * t);
			o[1] = float(h[i * 3 + 1] * (1.0 - t) + ground.g * t);
			o[2] = float(h[i * 3 + 2] * (1.0 - t) + ground.b * t);
		}
	}
	return b;
}

void sun_position(double latitude_deg, double day_of_year, double solar_hour, double &elevation, double &azimuth) {
	const double lat = latitude_deg * M_PI / 180.0;
	// Declination (Cooper 1969) and hour angle (15 degrees per hour from solar noon).
	const double decl = 23.44 * M_PI / 180.0 * std::sin(2.0 * M_PI * (284.0 + day_of_year) / 365.0);
	const double h = (solar_hour - 12.0) * 15.0 * M_PI / 180.0;
	const double se = std::sin(lat) * std::sin(decl) + std::cos(lat) * std::cos(decl) * std::cos(h);
	elevation = std::asin(std::clamp(se, -1.0, 1.0));
	// Compass azimuth: from north, clockwise (morning east, afternoon west).
	azimuth = std::atan2(-std::sin(h) * std::cos(decl), std::cos(lat) * std::sin(decl) - std::sin(lat) * std::cos(decl) * std::cos(h));
	if (azimuth < 0.0) {
		azimuth += 2.0 * M_PI;
	}
}

} // namespace marisim::sky
