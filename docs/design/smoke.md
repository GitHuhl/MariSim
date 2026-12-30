# Exhaust smoke

`native/src/physics/smoke.*`, `assets/sim/smoke_renderer.gd`, `smoke.gdshader`

Smoke leaves a ship at the points her maker [named in the model](../VESSELS.md#smoke). It is for looking
at only: the physics never reads it back.

## How much

The amount is in proportion to the power the engines are making at that moment:

- **Propellers:** revolutions times torque, added up over every shaft at its own diameter. Torque comes from the thrust curve of the
  [handling model](manoeuvring.md), through a typical propeller's ratio of the two (Wageningen B4, pitch
  ratio 0.8). Held still, half the revolutions take an eighth of the power.
- **Thrusters, pods and outboards:** 6.5 W per newton at full thrust, falling with thrust to the power 1.5.

The built-in ship makes about 1700 kW held still at full revolutions. The exhaust gas follows from the
power (about 7 kg per kWh, at 600 K), and gives the speed it leaves the pipe and how strongly it rises. A
pipe with no width given is sized for 25 m/s at full power.

How dark a given power looks was set by eye.

## Where it goes

Each outlet sends out ten puffs a second. A puff's path is a formula from the moment it leaves, so puffs
cost nothing per step and stay smooth at any frame rate or speed of time:

- The jet and the ship's own speed die away and leave the wind's.
- It rises as Briggs (1975) gives for a hot plume bent over by wind: with time to the power 2/3, less in
  more wind.
- It widens as it rises and with the wind's turbulence, and thins in proportion. After 14 s at most it is
  gone.

Each puff keeps the wind it left in, so gusts and shifts make the plume wander, and a weather change affects
new puffs only. The wind is the same at every height, and the superstructure
doesn't disturb it. There are never more than 512 puffs: beyond about three outlets, each sends them out
less often, and thicker.

## Drawing

One soft, camera-facing shape per puff, stretched toward the next so they join into one plume. All have the
same colour, so they needn't be sorted. They are lit by the Sun, Moon and sky once per corner, and cast
and receive no shadows. Puffs close to the camera fade out, because they would cover the whole screen.
