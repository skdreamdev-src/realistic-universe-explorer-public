# M8 data import report

Generator: `Tools/Data/build_m8_data.py` 1.1.0; sources in `Data/Sources/m8/manifest.json`.

- Leap seconds: 28 entries, last 2017-01-01 (TAI-UTC = 37 s); file expires 28 June 2027.
- Eclipse test vectors: 22 solar and 22 lunar eclipses (2021-2030).
- Bright stars: 8785 Hipparcos stars with V < 6.5 (8448 with parallax better than 50%); 338 carry an IAU name.
- Moon table: 36526 daily states JD 2433282.5 to 2469807.5; estimated cubic-Hermite error at 1-day spacing <= 5030 m.

Mean temperatures and J2000 state vectors are added to the solar-system catalog by `Tools/Data/build_solar_system_catalog.py` 1.1.0.
