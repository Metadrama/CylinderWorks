import 'package:cylinderworks/ui/engine_state.dart';
import 'package:cylinderworks/ui/inspection.dart';
import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';

Widget _inspection(Map<Object?, Object?>? snapshot, {int engineId = 0}) {
  return MaterialApp(
    home: Scaffold(
      body: SingleChildScrollView(
        child: SizedBox(
          width: 280,
          child: Inspection(
            state: EngineControlsState.fromMap({
              'engineId': engineId,
              'headTempK': 410.0,
              'paused': engineId == 1,
            }),
            snapshot: snapshot,
          ),
        ),
      ),
    ),
  );
}

void main() {
  testWidgets('device heat is distinct from simulated head temperature', (tester) async {
    await tester.pumpWidget(_inspection(const {
      'deviceThermal': 3,
      'thermalHeadroom': 1.12,
      'physicsMs': 2.75,
      'simBacklogMs': 12,
      'renderScale': 0.75,
      'simRate': 0.64,
      'simLimited': true,
    }));
    expect(find.textContaining('410 K'), findsOneWidget);
    expect(find.text('Severe'), findsOneWidget);
    expect(find.text('1.12'), findsOneWidget);
    expect(find.textContaining('severe throttling'), findsOneWidget);
    expect(find.text('2.75 ms'), findsOneWidget);
    expect(find.text('12.0 ms'), findsOneWidget);
    expect(find.text('75%'), findsOneWidget);
    expect(find.text('0.64×'), findsOneWidget);
    expect(find.text('Yes'), findsOneWidget);
    expect(tester.takeException(), isNull);
  });

  testWidgets('paused two-stroke still shows timing without thermal sensors', (tester) async {
    await tester.pumpWidget(_inspection(const {
      'deviceThermal': -1,
      'thermalHeadroom': -1.0,
      'physicsMs': 0,
      'simBacklogMs': 0,
      'renderScale': 1,
      'simRate': 0,
      'simLimited': false,
    }, engineId: 1));
    expect(find.text('Unavailable'), findsNWidgets(2));
    expect(find.text('0.00 ms'), findsOneWidget);
    expect(find.text('0.00×'), findsOneWidget);
    expect(find.text('No'), findsOneWidget);
    expect(tester.takeException(), isNull);
  });

  testWidgets('legacy and invalid values never invent a healthy device', (tester) async {
    await tester.pumpWidget(_inspection(null));
    expect(find.text('Device & simulation'), findsNothing);
    await tester.pumpWidget(_inspection(const {'rpm': 1000}));
    expect(find.text('Device & simulation'), findsNothing);
    await tester.pumpWidget(_inspection(const {
      'deviceThermal': 9,
      'thermalHeadroom': double.nan,
      'simRate': '1.0',
      'renderScale': double.infinity,
    }));
    expect(find.text('Unavailable'), findsNWidgets(2));
    expect(find.text('Normal'), findsNothing);
    expect(tester.takeException(), isNull);
  });
}
