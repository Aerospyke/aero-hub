import QtQuick 2.15
import QtQuick.Controls 2.15

Rectangle {
  id: root
  // The vehicle whose attitude and heading is shown in the Hub. Index 0 is the first entry in our settings ini file
  readonly property var selectedVehicle: px4Vehicles[vehicleSelector.currentIndex]
  // PX4 reports metric units. The instruments are drawn in knots, feet and thousands of feet per minute.
  readonly property real metersPerSecondToKnots: 1.943844
  readonly property real metersToFeet: 3.28084
  readonly property real metersPerSecondToThousandFeetPerMinute: 0.19685
  // Live odometry is what makes a vehicle's instruments worth showing.
  readonly property bool hasTelemetry: selectedVehicle !== undefined && selectedVehicle.odometryFresh
  readonly property color overlayColor: "#d90d1620"
  readonly property int overlayMargin: 16
  color: "#0d1620"
  border.color: "#243140"
  border.width: 1
  radius: 6

  Column {
    anchors.centerIn: parent
    spacing: 12

    Text {
      anchors.horizontalCenter: parent.horizontalCenter
      text: "Hub"
      color: "#c8d1dc"
      font.pixelSize: 20
      font.bold: true
    }

    ComboBox {
      id: vehicleSelector
      width: attitudeStage.width
      model: px4Vehicles
      displayText: root.selectedVehicle ? root.selectedVehicle.vehicleNamespace : ""
      delegate: ItemDelegate {
        required property var modelData
        required property int index
        width: vehicleSelector.width
        text: modelData.vehicleNamespace
        highlighted: vehicleSelector.highlightedIndex === index
      }
    }

    Rectangle {
      id: attitudeStage
      width: 330
      height: 330
      radius: 6
      color: "#000000"

      ElectronicAttitudeDirectionIndicator {
        anchors.centerIn: parent
        // scaleRatio: 8.5
        adi.angleOfAttack: 0
        adi.sideSlipAngle: 0
        adi.roll: root.selectedVehicle.rollDeg
        adi.pitch: root.selectedVehicle.pitchDeg
        adi.slipSkid: 0
        adi.turnRate: 0
        adi.dotH: 0
        adi.dotV: 0
        adi.fdPitch: 0
        adi.fdRoll: 0
        adi.dotHVisible: false
        adi.dotVVisible: false
        adi.fdVisible: false
        adi.stallVisible: false

        asi.airspeed: root.selectedVehicle.groundSpeedMps * root.metersPerSecondToKnots
        asi.bugValue: 0

        alt.altitude: -root.selectedVehicle.downM * root.metersToFeet
        alt.bugValue: 0

        hsi.heading: root.selectedVehicle.headingDeg
        hsi.bugValue: 0

        vsi.climbRate: root.selectedVehicle.climbRateMps * root.metersPerSecondToThousandFeetPerMinute

        labels.airspeedBug: 0
        labels.machNumber: 0
        labels.altitudeBug: 0
        labels.pressure: flight_telemetry.pressure
        labels.pressureMode: flight_telemetry.pressureMode
        labels.flightMode: root.selectedVehicle.navState
        labels.speedMode: flight_telemetry.speedMode
        labels.lnav: flight_telemetry.lateralNavigationMode
        labels.vnav: flight_telemetry.verticalNavigationMode
      }
      // Covers the instruments when the selected vehicle sends no live odometry.
      Rectangle {
        anchors.fill: parent
        radius: attitudeStage.radius
        color: root.overlayColor
        visible: !root.hasTelemetry

        Text {
          anchors.centerIn: parent
          width: parent.width - 2 * root.overlayMargin
          horizontalAlignment: Text.AlignHCenter
          wrapMode: Text.WordWrap
          text: "No live telemetry\n" + (root.selectedVehicle ? root.selectedVehicle.vehicleNamespace + " (" + root.selectedVehicle.linkState + ")" : "")
          color: "#e6c35c"
          font.pixelSize: 16
        }
      }
    }
  }
}
