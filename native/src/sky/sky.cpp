#include "sky.h"

#include "cie.h"

#include <array> // PragueSkyModel.h uses std::array without including it

#include "../../thirdparty/pragueskymodel/PragueSkyModel.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <limits>
#include <thread>

namespace marisim::sky {

namespace {

constexpr double SUN_ANGULAR_RADIUS = 0.004654793; // rad, as the model
// Natural night sky away from towns (airglow, zodiacal light, unresolved stars): ~22 mag per
// square arcsecond in V, i.e. ~0.2 mcd/m^2 (in Y units). The catalogue's stars are drawn on top.
constexpr double NIGHT_LUMINANCE = 0.0002 / 683.0;
constexpr double MOON_RADIUS = 1737.4; // km
constexpr double MOON_MEAN_DISTANCE = 384400.0; // km
// Visual (V ~ photopic) illuminance of a zero-magnitude source above the atmosphere, lux.
constexpr double LUX_MAG0 = 2.54e-6;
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

double moon_reflectance(double nm) {
	// Lunar disc-integrated reflectance rises steadily toward the red (ROLO, Kieffer & Stone 2005;
	// ~0.07 at 400 nm, ~0.13 at 700 nm). Only its shape matters here: the brightness comes from
	// the Moon's magnitude.
	return std::max(0.01, 0.10 * (1.0 + 0.0021 * (nm - 550.0)));
}

double moon_disc_shading_mean(double phase_angle) {
	// Mean over the visible disc of the Lommel-Seeliger law mu0 / (mu0 + mu), the Moon's
	// regolith (no limb darkening, sharp terminator), for a Sun at `phase_angle` from the viewer.
	const int n = 64;
	const double sx = std::sin(phase_angle), sz = std::cos(phase_angle);
	double sum = 0.0;
	int count = 0;
	for (int j = 0; j < n; ++j) {
		for (int i = 0; i < n; ++i) {
			const double x = (i + 0.5) / n * 2.0 - 1.0, y = (j + 0.5) / n * 2.0 - 1.0;
			const double r2 = x * x + y * y;
			if (r2 >= 1.0) {
				continue;
			}
			const double mu = std::sqrt(1.0 - r2);
			const double mu0 = x * sx + mu * sz;
			sum += mu0 > 0.0 ? mu0 / (mu0 + mu) : 0.0;
			++count;
		}
	}
	return count ? sum / count : 0.0;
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
	// The Sun above the air, on the CIE grid: the model's solar radiance toward a zenith sun with
	// its transmittance divided out.
	const PragueSkyModel::Parameters zenith = model->computeParameters(PragueSkyModel::Vector3(0.0, 0.0, 0.0),
			PragueSkyModel::Vector3(0.0, 0.0, 1.0), M_PI / 2.0, 0.0, avail.visibility_max, 0.1);
	solar_toa.assign(CIE_COUNT, 0.0);
	moon_y_per_unit = 0.0;
	for (int k = 0; k < CIE_COUNT; ++k) {
		const double nm = CIE_START + k * CIE_STEP;
		const double t = model->transmittance(zenith, nm, std::numeric_limits<double>::max());
		const double l = model->sunRadiance(zenith, nm);
		solar_toa[k] = (t > 1e-6 && std::isfinite(l)) ? l / t : 0.0;
		moon_y_per_unit += CIE_XYZ[k][1] * solar_toa[k] * moon_reflectance(nm) * CIE_STEP;
	}
	return true;
}

double Sky::night_fade(double elevation) const {
	return elevation >= avail.elevation_min ? 1.0 : std::exp((elevation - avail.elevation_min) / TWILIGHT_FADE);
}

Rgb Sky::source_sky(double elevation, double azimuth, const Conditions &c, double x, double y, double z, const double *scale) const {
	Rgb out;
	const double e = std::clamp(elevation, avail.elevation_min, avail.elevation_max);
	const PragueSkyModel::Parameters p = model->computeParameters(PragueSkyModel::Vector3(0.0, 0.0, 0.0), to_model(x, y, z), e,
			model_azimuth(azimuth), std::clamp(c.visibility, avail.visibility_min, avail.visibility_max),
			std::clamp(c.albedo, avail.albedo_min, avail.albedo_max));
	for (int ch = 0; ch < avail.channels; ++ch) {
		const double l = model->skyRadiance(p, avail.channel_start + (ch + 0.5) * avail.channel_width);
		if (std::isfinite(l) && l > 0.0) {
			add(out, channel_rgb[ch], scale ? l * scale[ch] : l);
		}
	}
	const double fade = night_fade(elevation);
	out.r *= fade;
	out.g *= fade;
	out.b *= fade;
	return out;
}

bool Sky::moonlit(const Conditions &c) const {
	// The moonlit sky is ~10^-6 of the sunlit one: only worth evaluating once the sun is down.
	return c.moon_elevation > avail.elevation_min - 6.0 * TWILIGHT_FADE && c.sun_elevation < 0.0 && moon_y_per_unit > 0.0;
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
	// The model is for the sky above the horizon: look along the horizon at most.
	const double x = dx / len, y = std::max(dy / len, 1e-4), z = dz / len;
	out = source_sky(c.sun_elevation, c.sun_azimuth, c, x, y, z, nullptr);
	if (moonlit(c)) {
		// The moonlit sky is the sunlit sky for a sun where the Moon is, scaled channel by
		// channel by the Moon's spectrum over the Sun's (same scattering, dimmer, redder light).
		const std::vector<double> k = moon_channel_scale(c);
		add(out, source_sky(c.moon_elevation, c.moon_azimuth, c, x, y, z, k.data()), 1.0);
	}
	const Rgb night = xyz_to_rgb(0.85 * NIGHT_LUMINANCE, NIGHT_LUMINANCE, 1.6 * NIGHT_LUMINANCE); // bluish
	add(out, night, 1.0);
	return out;
}

double Sky::moon_toa_illuminance(const Conditions &c) const {
	// Allen's phase law for the Moon's V magnitude, plus distance; illuminance above the air.
	const double a = std::fabs(c.moon_phase_angle) * 180.0 / M_PI;
	const double mag = -12.73 + 0.026 * a + 4e-9 * a * a * a * a + 5.0 * std::log10(c.moon_distance / MOON_MEAN_DISTANCE);
	return LUX_MAG0 * std::pow(10.0, -0.4 * mag);
}

std::vector<double> Sky::moon_channel_scale(const Conditions &c) const {
	// Moon / Sun irradiance above the air, per channel: k x reflectance / (the Sun's solid angle:
	// solar_toa is the disc's radiance), with k setting the Moon's visual illuminance.
	const double k = moon_toa_illuminance(c) / 683.0 / moon_y_per_unit / (M_PI * SUN_ANGULAR_RADIUS * SUN_ANGULAR_RADIUS);
	std::vector<double> out(avail.channels);
	for (int ch = 0; ch < avail.channels; ++ch) {
		out[ch] = k * moon_reflectance(avail.channel_start + (ch + 0.5) * avail.channel_width);
	}
	return out;
}

Rgb Sky::moon_light(const Conditions &c) const {
	Rgb out;
	if (!model || c.moon_elevation < -0.01) {
		return out;
	}
	const double ce = std::cos(c.moon_elevation);
	const double az = model_azimuth(c.moon_azimuth);
	const PragueSkyModel::Vector3 dir(std::cos(az) * ce, std::sin(az) * ce, std::sin(c.moon_elevation));
	const PragueSkyModel::Parameters p = model->computeParameters(PragueSkyModel::Vector3(0.0, 0.0, 0.0), dir,
			std::clamp(c.moon_elevation, avail.elevation_min, avail.elevation_max), az,
			std::clamp(c.visibility, avail.visibility_min, avail.visibility_max), std::clamp(c.albedo, avail.albedo_min, avail.albedo_max));
	const double k = moon_toa_illuminance(c) / 683.0 / moon_y_per_unit;
	double x = 0.0, y = 0.0, z = 0.0;
	for (int i = 0; i < CIE_COUNT; ++i) {
		const double nm = CIE_START + i * CIE_STEP;
		const double t = model->transmittance(p, nm, std::numeric_limits<double>::max());
		const double l = k * solar_toa[i] * moon_reflectance(nm) * (std::isfinite(t) ? t : 0.0);
		x += CIE_XYZ[i][0] * l * CIE_STEP;
		y += CIE_XYZ[i][1] * l * CIE_STEP;
		z += CIE_XYZ[i][2] * l * CIE_STEP;
	}
	return xyz_to_rgb(x, y, z);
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

	b.moon_irradiance = moon_light(c);
	if (c.moon_elevation > -M_PI / 2.0) {
		b.moon_angular_radius = std::asin(MOON_RADIUS / c.moon_distance);
		const double omega = M_PI * b.moon_angular_radius * b.moon_angular_radius;
		const double mean = moon_disc_shading_mean(c.moon_phase_angle);
		const double k = mean > 1e-6 ? 1.0 / (omega * mean) : 0.0;
		b.moon_radiance = { b.moon_irradiance.r * k, b.moon_irradiance.g * k, b.moon_irradiance.b * k };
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
