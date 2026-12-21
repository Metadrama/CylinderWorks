import 'package:flutter/foundation.dart';

/// When true, a one-finger drag on the viewport slides the whole engine across
/// the ground plane instead of orbiting the camera. Toggled from the camera
/// controls (the move button) and read by the platform views.
final ValueNotifier<bool> assemblyMoveMode = ValueNotifier<bool>(false);
