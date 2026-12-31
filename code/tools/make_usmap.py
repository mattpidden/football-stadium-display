#!/usr/bin/env python3
"""Makes src/usmap_data.h: the US map and team home cities for the kickoff show.

    python3 make_usmap.py atlas.json us_cities.csv > ../src/usmap_data.h

atlas.json     https://cdn.jsdelivr.net/npm/us-atlas@3/states-10m.json (US Census outlines)
us_cities.csv  https://github.com/kelvins/US-Cities-Database (csv/us_cities.csv)
"""
import csv, json, math, sys

WIDTH = 9600  # map units across the lower 48 (20 per pixel when the map fills the screen)
TOL = 7       # how far an outline may move when it's simplified, in map units

# ESPN team id -> home city. College teams aren't listed with a venue by ESPN.
NFL = """1 Atlanta GA|2 Orchard Park NY|3 Chicago IL|4 Cincinnati OH|5 Cleveland OH|6 Arlington TX|7 Denver CO
8 Detroit MI|9 Green Bay WI|10 Nashville TN|11 Indianapolis IN|12 Kansas City MO|13 Las Vegas NV|14 Inglewood CA
15 Miami Gardens FL|16 Minneapolis MN|17 Foxborough MA|18 New Orleans LA|19 East Rutherford NJ|20 East Rutherford NJ
21 Philadelphia PA|22 Glendale AZ|23 Pittsburgh PA|24 Inglewood CA|25 Santa Clara CA|26 Seattle WA|27 Tampa FL
28 Landover MD|29 Charlotte NC|30 Jacksonville FL|33 Baltimore MD|34 Houston TX"""
CFB = """2636 San Antonio TX|235 Memphis TN|249 Denton TX|349 West Point NY|2226 Boca Raton FL|202 Tulsa OK|58 Tampa FL
151 Greenville NC|5 Birmingham AL|2655 New Orleans LA|2426 Annapolis MD|218 Philadelphia PA|242 Houston TX|2429 Charlotte NC
154 Winston-Salem NC|2390 Miami Gardens FL|97 Louisville KY|228 Clemson SC|24 Stanford CA|2567 Dallas TX|258 Charlottesville VA
150 Durham NC|153 Chapel Hill NC|221 Pittsburgh PA|259 Blacksburg VA|52 Tallahassee FL|103 Chestnut Hill MA|183 Syracuse NY
152 Raleigh NC|25 Berkeley CA|59 Atlanta GA|254 Salt Lake City UT|252 Provo UT|2641 Lubbock TX|12 Tucson AZ|248 Houston TX
197 Stillwater OK|2116 Orlando FL|239 Waco TX|66 Ames IA|9 Tempe AZ|2132 Cincinnati OH|38 Boulder CO|2628 Fort Worth TX
277 Morgantown WV|2305 Lawrence KS|2306 Manhattan KS|2294 Iowa City IA|84 Bloomington IN|26 Pasadena CA|30 Los Angeles CA
2483 Eugene OR|264 Seattle WA|194 Columbus OH|275 Madison WI|158 Lincoln NE|77 Evanston IL|213 University Park PA|356 Champaign IL
130 Ann Arbor MI|135 Minneapolis MN|120 College Park MD|127 East Lansing MI|2509 West Lafayette IN|164 Piscataway NJ
2335 Lynchburg VA|55 Jacksonville AL|2393 Murfreesboro TN|338 Kennesaw GA|48 Newark DE|2229 Miami FL|98 Bowling Green KY
2623 Springfield MO|166 Las Cruces NM|2534 Huntsville TX|87 South Bend IN|41 East Hartford CT|2649 Toledo OH|193 Oxford OH
195 Athens OH|2084 Buffalo NY|2711 Kalamazoo MI|113 Amherst MA|2117 Mount Pleasant MI|2199 Ypsilanti MI|189 Bowling Green OH
2309 Kent OH|2050 Muncie IN|2006 Akron OH|16 Sacramento CA|167 Albuquerque NM|2449 Fargo ND|2005 Colorado Springs CO
2439 Las Vegas NV|2751 Laramie WY|2440 Reno NV|23 San Jose CA|62 Honolulu HI|2459 DeKalb IL|2638 El Paso TX|68 Boise ID
326 San Marcos TX|204 Corvallis OR|278 Fresno CA|21 San Diego CA|328 Logan UT|265 Pullman WA|36 Fort Collins CO|61 Athens GA
251 Austin TX|2633 Knoxville TN|333 Tuscaloosa AL|2 Auburn AL|201 Norman OK|145 Oxford MS|57 Gainesville FL|96 Lexington KY
99 Baton Rouge LA|142 Columbia MO|2579 Columbia SC|344 Starkville MS|8 Fayetteville AR|245 College Station TX|238 Nashville TN
256 Harrisonburg VA|290 Statesboro GA|2026 Boone NC|276 Huntington WV|2247 Atlanta GA|324 Conway SC|295 Norfolk VA|309 Lafayette LA
2348 Ruston LA|6 Mobile AL|2032 Jonesboro AR|2572 Hattiesburg MS|2653 Troy AL|2433 Monroe LA"""
# Bowl and neutral-site cities that aren't anyone's home above.
OTHER = """Atlanta GA|Montgomery AL|Shreveport LA|Frisco TX|Boca Raton FL|Phoenix AZ|Bronx NY|New York NY|Boston MA
St. Petersburg FL|Little Rock AR|Canton OH|Washington DC|San Francisco CA|Detroit MI|Oakland CA|St. Louis MO|Omaha NE
Milwaukee WI|Carson CA|Miami Beach FL"""
# Where the csv has no such place, or it's under another name.
FIX = {('University Park', 'PA'): (40.812, -77.856), ('Foxborough', 'MA'): (42.091, -71.264),
       ('Orchard Park', 'NY'): (42.774, -78.787), ('Chestnut Hill', 'MA'): (42.335, -71.168),
       ('East Hartford', 'CT'): (41.760, -72.618), ('Miami Gardens', 'FL'): (25.958, -80.239),
       ('Honolulu', 'HI'): (21.295, -157.817), ('West Point', 'NY'): (41.387, -73.964),
       ('Winston-Salem', 'NC'): (36.100, -80.244), ('Landover', 'MD'): (38.908, -76.864), ('St. Petersburg', 'FL'): (27.768, -82.653), ('St. Louis', 'MO'): (38.633, -90.188)}

R = math.radians
def albers(lon, lat, lon0=-96, lat0=37.5, p1=29.5, p2=45.5):
    n = (math.sin(R(p1)) + math.sin(R(p2))) / 2
    c = math.cos(R(p1)) ** 2 + 2 * n * math.sin(R(p1))
    rho = lambda la: math.sqrt(c - 2 * n * math.sin(R(la))) / n
    th = n * R(lon - lon0)
    return rho(lat) * math.sin(th), -(rho(lat0) - rho(lat) * math.cos(th))

atlas = json.load(open(sys.argv[1]))
sx, sy = atlas['transform']['scale']; tx, ty = atlas['transform']['translate']
arcs = []
for a in atlas['arcs']:
    x = y = 0; pts = []
    for dx, dy in a:
        x += dx; y += dy; pts.append((x * sx + tx, y * sy + ty))
    arcs.append(pts)

NAMES = {}
CENTRE = {}
for r in csv.DictReader(open(sys.argv[2])):
    NAMES[r['STATE_NAME']] = r['STATE_CODE']
cities = {(r['CITY'].lower(), r['STATE_CODE']): (float(r['LATITUDE']), float(r['LONGITUDE']))
          for r in csv.DictReader(open(sys.argv[2]))}

lower48 = [g for g in atlas['objects']['states']['geometries']
           if g['properties']['name'] in NAMES and g['properties']['name'] not in ('Alaska', 'Hawaii', 'Puerto Rico')]
hawaii = [g for g in atlas['objects']['states']['geometries'] if g['properties']['name'] == 'Hawaii']
rings = lambda g: [r for p in (g['arcs'] if g['type'] == 'MultiPolygon' else [g['arcs']]) for r in p]
used = {i if i >= 0 else ~i for g in lower48 for r in rings(g) for i in r}
xs = [albers(*p) for i in used for p in arcs[i]]
x0, x1 = min(p[0] for p in xs), max(p[0] for p in xs); y0 = min(p[1] for p in xs); y1 = max(p[1] for p in xs)
K = WIDTH / (x1 - x0)
def place(lon, lat):
    if lon < -150:  # Hawaii: an inset below California and Arizona
        x, y = albers(lon, lat, -157, 20.5, 8, 18)
        return round(x * K * 1.3 + 2100), round(y * K * 1.3 + (y1 - y0) * K - 420)
    x, y = albers(lon, lat)
    return round((x - x0) * K), round((y - y0) * K)

def simplify(p):
    if len(p) < 3: return p
    (ax, ay), (bx, by) = p[0], p[-1]
    L = math.hypot(bx - ax, by - ay)
    best, at = -1, 0
    for i in range(1, len(p) - 1):
        px, py = p[i]
        d = abs((bx - ax) * (ay - py) - (ax - px) * (by - ay)) / L if L else math.hypot(px - ax, py - ay)
        if d > best: best, at = d, i
    if best <= TOL: return [p[0], p[-1]]
    return simplify(p[:at + 1])[:-1] + simplify(p[at:])

def area(p): return abs(sum(p[i - 1][0] * p[i][1] - p[i][0] * p[i - 1][1] for i in range(len(p)))) / 2

out, index, states = [], {}, []
for g in sorted(lower48 + hawaii, key=lambda g: g['properties']['name']):
    refs, box = [], [99999, 99999, -99999, -99999]
    for r in rings(g):
        full = [place(*q) for i in r for q in (arcs[i] if i >= 0 else arcs[~i])]
        if area(full) < 700 and g['properties']['name'] != 'District of Columbia': continue  # specks
        for i in r:
            k = i if i >= 0 else ~i
            if k not in index:
                index[k] = len(out); out.append(simplify([place(*q) for q in arcs[k]]))
            refs.append(index[k])  # which way round doesn't matter for filling
            for x, y in out[index[k]]:
                box = [min(box[0], x), min(box[1], y), max(box[2], x), max(box[3], y)]
    if refs: states.append((g['properties']['name'], NAMES[g['properties']['name']], refs, box))

place_list, where, missing = [], {}, []
def city(name, st):
    if (name, st) not in where:
        ll = FIX.get((name, st)) or cities.get((name.lower(), st))
        if not ll: missing.append(f'{name} {st}'); return 0
        where[(name, st)] = len(place_list); place_list.append((name, st, *place(ll[1], ll[0])))
    return where[(name, st)]
teams = []
for nfl, text in ((1, NFL), (0, CFB)):
    for t in text.replace('\n', '|').split('|'):
        i, rest = t.split(' ', 1); name, st = rest.rsplit(' ', 1)
        teams.append((nfl, int(i), city(name, st)))
for t in OTHER.replace('\n', '|').split('|'): city(*t.rsplit(' ', 1))
if missing: sys.exit('add to FIX: ' + ', '.join(missing))

w = sys.stdout.write
w('// Made by tools/make_usmap.py. Don\'t edit by hand.\n#pragma once\n#include <Arduino.h>\n\nnamespace usmap {\n\n')
w(f'constexpr int MAP_W = {WIDTH}, MAP_H = {round((y1 - y0) * K)};  // map units, lower 48\n\n')
w('// Borders, each stored once: two states share the one between them. x, y pairs.\nconst int16_t POINTS[] PROGMEM = {\n')
starts, n = [0], 0
for a in out:
    w('  ' + ', '.join(f'{x},{y}' for x, y in a) + ',\n'); n += len(a); starts.append(n)
w('};\n// Where each border starts in POINTS (in pairs), and the end of the last.\nconst uint16_t BORDERS[] PROGMEM = {' + ','.join(map(str, starts)) + '};\n')
w(f'constexpr int BORDER_COUNT = {len(out)};\n\n// The borders round each state.\nconst uint16_t STATE_BORDERS[] PROGMEM = {{')
w(','.join(str(r) for s in states for r in s[2]) + '};\n\nstruct State {\n  const char* name;\n  const char* code;\n  uint16_t first, count;  // in STATE_BORDERS\n  int16_t x0, y0, x1, y1;\n};\nconst State STATES[] = {\n')
k = 0
for name, code, refs, b in states:
    w(f'    {{"{name}", "{code}", {k}, {len(refs)}, {b[0]}, {b[1]}, {b[2]}, {b[3]}}},\n'); k += len(refs)
w(f'}};\nconstexpr int STATE_COUNT = {len(states)};\n\nstruct City {{\n  const char* name;\n  const char* state;\n  int16_t x, y;\n}};\nconst City CITIES[] = {{\n')
for c in place_list: w(f'    {{"{c[0]}", "{c[1]}", {c[2]}, {c[3]}}},\n')
w(f'}};\nconstexpr int CITY_COUNT = {len(place_list)};\n\n// Home cities by ESPN team id.\nstruct Home {{\n  bool nfl;\n  uint16_t team;\n  uint8_t city;\n}};\nconst Home HOMES[] = {{\n')
for t in teams: w(f'    {{{"true" if t[0] else "false"}, {t[1]}, {t[2]}}},\n')
w(f'}};\nconstexpr int HOME_COUNT = {len(teams)};\n\n}}  // namespace usmap\n')
print(f'{n} points, {len(out)} borders, {len(states)} states, {len(place_list)} cities, {len(teams)} teams, height {round((y1-y0)*K)}', file=sys.stderr)
