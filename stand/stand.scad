// "L" (ㄴ) stand feet for GUITION JC8012P4A1 10.1" display, landscape, upright (90°).
// Two mirrored feet, each bolted (M3) to one OUTER brass insert on the
// bottom long edge of the monitor back. The middle insert is not used.
// The insert sits in a cylindrical boss that protrudes from the monitor back;
// the boss drops into a pocket in the front face of the upright plate, and an
// M3 bolt is driven from BEHIND the plate (counterbore on the back face) into the insert.
//
// Coordinates: X = along the monitor's long (bottom) edge,
//              Y = depth (monitor front glass at -mon_th, monitor back at 0, base runs to +Y),
//              Z = up. The monitor's bottom edge rests on the base top.
// Print orientation: exactly as modeled (base flat on the bed). No supports:
// the horizontal pocket, bolt hole and counterbore are teardrop-shaped.
//
// Usage: openscad -D 'part="left"' -o stand_left.stl stand.scad

/* ---------- measured / user-supplied values (mm) ---------- */
monitor_w       = 234;    // monitor long edge (user: 23.4 cm)
insert_span     = 213.5;  // centre distance of the two OUTER inserts (user: 21.35 cm)
insert_h        = 15;     // monitor bottom edge -> boss/insert centre (user: 1.5 cm)
boss_d          = 7.5;    // insert boss outer diameter (user: "둘레 75" = 7.5 mm dia)
boss_h          = 4.5;    // boss protrusion from the monitor back (user: "45" = 4.5 mm)
insert_depth    = 8;      // brass insert thread depth (user: 8 mm)
mon_th          = 8;      // monitor thickness glass->back plate (user: 8 mm; only sets front foot length)

/* ---------- derived insert position ---------- */
// Assumes the outer inserts are symmetric on the long edge (photo 3 agrees): ~10.25 mm from each side.
hole_from_side  = (monitor_w - insert_span) / 2;

/* ---------- boss pocket / fastener ---------- */
pocket_clear    = 0.4;    // diametral clearance for the boss
pocket_d        = boss_d + pocket_clear;  // 7.9
pocket_depth    = boss_h + 0.5;           // 5.0: boss bottoms out never, monitor back seats on plate
web_t           = 5;      // plate material between pocket floor and counterbore (sized for M3x12)
cbore_d         = 6.5;    // socket head (5.5) + clearance
cbore_depth     = 3.0;    // counterbore depth into the back face
hole_d          = 3.4;    // M3 clearance
bolt_len        = 12;     // M3 socket head bolt length (user has M3x12 only)

/* ---------- stand geometry ---------- */
foot_w          = 30;     // foot width along X (outer face flush with monitor side)
base_t          = 5;      // base plate thickness (user: 5 mm)
plate_t         = pocket_depth + web_t + cbore_depth;  // upright plate thickness (11)
upright_h       = 30;     // upright plate height ABOVE THE BASE TOP (user: 30 mm; total height 35)
back_depth      = 100;    // base length behind the monitor back (anti-tip, backward)
front_ext       = 30;     // base length in front of the glass (anti-tip, forward)
gusset_w        = 6;      // ONE gusset on the inner side; outer side kept open for the driver
gusset_len      = 45;     // gusset run along the base
gusset_h        = upright_h - 2;  // gusset height above the base
edge_chamfer    = 1.0;    // chamfer on outer base edges
driver_d        = 20;     // driver handle diameter that must pass behind the bolt (check only)

/* ---------- output ---------- */
part            = "both";  // "left" | "right" | "both" (print plate) | "assembly" (preview)
$fn             = 64;

eps = 0.01;
hole_z = base_t + insert_h;
gap    = pocket_depth - boss_h;          // air gap in front of the boss face
engage = bolt_len - web_t - gap;         // thread engagement in the insert

assert(engage <= insert_depth - 1, "Bolt too long: would bottom out in the 8 mm insert");
assert(engage >= 4, "Bolt too short: less than 4 mm thread engagement");
assert(hole_z + pocket_d / 2 + 3 <= base_t + upright_h, "Upright plate too short");
assert(hole_from_side - pocket_d / 2 >= 2, "Pocket too close to the foot's outer face");
assert(hole_from_side + driver_d / 2 <= foot_w - gusset_w, "Gusset blocks the driver; widen foot_w");
assert(hole_z - driver_d / 2 >= base_t, "Base blocks the driver handle");
echo(str("Bolt M3x", bolt_len, ": web ", web_t, " + gap ", gap, " -> engagement ", engage,
         " mm of ", insert_depth, " mm insert; plate ", plate_t, " mm"));

// 2D teardrop (tip toward +Y of the 2D plane) so horizontal holes print without supports.
module teardrop2d(d) {
    r = d / 2;
    union() {
        circle(r = r);
        polygon([[-r * cos(45), r * sin(45)], [0, r * sqrt(2)], [r * cos(45), r * sin(45)]]);
    }
}

// Horizontal hole along Y, centred at (x, z), from y0 to y1 (y0 < y1), tip pointing +Z.
module hole_y(x, z, d, y0, y1) {
    translate([x, y1, z]) rotate([90, 0, 0])
        linear_extrude(height = y1 - y0) teardrop2d(d);
}

// L profile in the YZ plane (2D: [y, z]), extruded along X.
module l_profile() {
    y_front = -mon_th - front_ext;
    c = edge_chamfer;
    polygon([
        [y_front + c, 0],
        [back_depth - c, 0],
        [back_depth, c],
        [back_depth, base_t - c],
        [back_depth - c, base_t],
        [plate_t, base_t],
        [plate_t, base_t + upright_h - c],
        [plate_t - c, base_t + upright_h],
        [0, base_t + upright_h],
        [0, base_t],
        [y_front + c, base_t],
        [y_front, base_t - c],
        [y_front, c],
    ]);
}

module gusset() {
    rotate([90, 0, 90]) linear_extrude(height = gusset_w)
        polygon([
            [plate_t - eps, base_t - eps],
            [plate_t + gusset_len, base_t - eps],
            [plate_t - eps, base_t + gusset_h],
        ]);
}

// Left foot: outer face at x = 0 (flush with the monitor's left side edge).
module foot() {
    difference() {
        union() {
            rotate([90, 0, 90]) linear_extrude(height = foot_w) l_profile();
            translate([foot_w - gusset_w, 0, 0]) gusset();
        }
        // Boss pocket in the front face (monitor side)
        hole_y(hole_from_side, hole_z, pocket_d, -1, pocket_depth);
        // M3 clearance through the web
        hole_y(hole_from_side, hole_z, hole_d, pocket_depth - 1, plate_t + 1);
        // Counterbore for the bolt head on the back face
        hole_y(hole_from_side, hole_z, cbore_d, plate_t - cbore_depth, plate_t + 1);
        // Relief groove in the inner corner so the monitor's bottom-back edge seats flush
        translate([-1, 0, base_t]) rotate([0, 90, 0]) cylinder(r = 1, h = foot_w + 2, $fn = 24);
    }
}

module right_foot() { mirror([1, 0, 0]) foot(); }

module monitor_ghost() {
    color("DimGray", 0.5)
        translate([0, -mon_th, base_t]) cube([monitor_w, mon_th, 150]);
    // insert bosses
    for (x = [hole_from_side, monitor_w - hole_from_side])
        color("Gold") translate([x, boss_h, hole_z]) rotate([90, 0, 0]) cylinder(d = boss_d, h = boss_h);
}

if (part == "left") {
    foot();
} else if (part == "right") {
    right_foot();
} else if (part == "both") {
    foot();
    translate([2 * foot_w + 10, 0, 0]) right_foot();
} else if (part == "assembly") {
    monitor_ghost();
    color("SteelBlue") foot();
    color("SteelBlue") translate([monitor_w, 0, 0]) right_foot();
}
