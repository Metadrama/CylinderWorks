#pragma once

// Original CylinderWorks 125-class reed-valve reference engine. Dimensions are
// design inputs in millimetres/cc, shared by the cutaway generator and solver.
// They are not measured from a production motorcycle.
namespace engine::reed {

inline constexpr double pi = 3.14159265358979323846;
inline constexpr double bore = 54.0;
inline constexpr double stroke = 54.5;
inline constexpr double radius = stroke * 0.5;
inline constexpr double rod = 105.0;
inline constexpr double crownY = 160.0;
inline constexpr double pinY = 132.25;
inline constexpr double pistonHeight = 62.0;
inline constexpr double clearanceCc = 11.5;
inline constexpr double chamberRoofY = 165.0213493705262;
inline constexpr double exhaustTiming = 95.0;
inline constexpr double transferTiming = 118.0;
inline constexpr double exhaustRoof = 33.194830347829125;
inline constexpr double transferRoof = 42.836931437402654;
inline constexpr double exhaustRoofY = 126.80516965217087;
inline constexpr double transferRoofY = 117.16306856259735;
inline constexpr double portBottomY = 101.5;
inline constexpr double exhaustWidth = 30.0;
inline constexpr double transferWidth = 18.0;
inline constexpr double displacementCc = 124.81704692344927;
inline constexpr double compression = 11.853656254212979;
inline constexpr double trappedCompression = 7.610739046096411;
// Effective well-mixed crankcase clearance at BDC (not an exact 3D free volume):
// the cutaway drum less crank webs, rod and piston-skirt intrusion, plus the
// connected reed and transfer passages. Approximate design estimate (~220 cc);
// the model holds case volume = caseMinCc + displaced swept volume, giving
// 344.82 cc at TDC and 220.00 cc at BDC.
inline constexpr double caseMinCc = 220.0;
inline constexpr double reedMaxLift = 4.0;
inline constexpr double reedWidth = 30.0;
inline constexpr double reedLength = 30.0;
inline constexpr double reedHeight = 32.0;
inline constexpr double reedHingeX = -45.5;
inline constexpr double reedHingeZ = -15.0;
inline constexpr double reedMaxAngle =
    0.13373158940994154;  // asin(reedMaxLift / reedWidth)
inline constexpr double plugX = 0.0;
inline constexpr double plugZ = 0.0;
inline constexpr double plugY = 161.5;
inline constexpr double minIdle = 1000.0;
inline constexpr double maxIdle = 3000.0;

}  // namespace engine::reed
