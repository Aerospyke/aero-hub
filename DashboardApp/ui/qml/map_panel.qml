import QtQuick 2.15
import QtQuick.Layouts 1.15
import QtQuick.Controls 2.15

// Map panel: one occupancy map per vehicle, drawn together at one metric scale.
Rectangle {
  id: root

  readonly property color panelColor: "#0d1620"
  readonly property color borderColor: "#243140"
  readonly property color textColor: "#c8d1dc"
  readonly property color mutedTextColor: "#8a96a5"
  readonly property color stageColor: "#5a6572"
  readonly property int panelMargin: 10
  readonly property int panelSpacing: 8
  readonly property int titleSize: 16
  readonly property int noteSize: 12
  readonly property real overlaidOpacity: 0.6
  readonly property real minSpanMeters: 1.0

  // Which vehicles' maps are drawn. The index matches mapFeeds. Every vehicle starts ticked.
  property var shown: mapFeeds.map(function () {
    return true
  })

  // The metric rectangle (metres) that covers every drawn map, and how many maps are drawn.
  readonly property var bounds: {
    var minX = Infinity
    var minY = Infinity
    var maxX = -Infinity
    var maxY = -Infinity
    var drawn = 0
    for (var i = 0; i < mapFeeds.length; ++i) {
      var feed = mapFeeds[i]
      if (!root.shown[i] || !feed.hasMap) {
        continue
      }
      minX = Math.min(minX, feed.originX)
      minY = Math.min(minY, feed.originY)
      maxX = Math.max(maxX, feed.originX + feed.mapWidth * feed.resolution)
      maxY = Math.max(maxY, feed.originY + feed.mapHeight * feed.resolution)
      drawn += 1
    }
    return {drawn: drawn, minX: minX, minY: minY, maxX: maxX, maxY: maxY}
  }
  readonly property real widthMeters: bounds.drawn > 0 ? Math.max(bounds.maxX - bounds.minX, minSpanMeters) : minSpanMeters
  readonly property real heightMeters: bounds.drawn > 0 ? Math.max(bounds.maxY - bounds.minY, minSpanMeters) : minSpanMeters
  readonly property real pixelsPerMeter: Math.min(stage.width / widthMeters, stage.height / heightMeters)

  color: panelColor
  border.color: borderColor
  border.width: 1
  radius: 6
  clip: true

  ColumnLayout {
    anchors.fill: parent
    anchors.margins: root.panelMargin
    spacing: root.panelSpacing

    Text {
      text: "Map"
      color: root.textColor
      font.pixelSize: root.titleSize
      font.bold: true
    }

    Flow {
      Layout.fillWidth: true
      spacing: root.panelSpacing

      Repeater {
        model: mapFeeds
        delegate: CheckBox {
          required property var modelData
          required property int index
          text: modelData.vehicleNamespace + (modelData.hasMap ? "" : " (no map yet)")
          checked: true
          palette.windowText: root.textColor
          onToggled: {
            var next = root.shown.slice()
            next[index] = checked
            root.shown = next
          }
        }
      }
    }

    Rectangle {
      id: stage
      Layout.fillWidth: true
      Layout.fillHeight: true
      color: root.stageColor
      radius: 4
      clip: true

      Item {
        id: mapArea
        anchors.centerIn: parent
        width: root.widthMeters * root.pixelsPerMeter
        height: root.heightMeters * root.pixelsPerMeter

        Repeater {
          model: mapFeeds
          delegate: Image {
            required property var modelData
            required property int index
            visible: root.shown[index] && modelData.hasMap
            cache: false
            smooth: false
            opacity: root.bounds.drawn > 1 ? root.overlaidOpacity : 1.0
            x: (modelData.originX - root.bounds.minX) * root.pixelsPerMeter
            y: (root.bounds.maxY - modelData.originY - modelData.mapHeight * modelData.resolution) * root.pixelsPerMeter
            width: modelData.mapWidth * modelData.resolution * root.pixelsPerMeter
            height: modelData.mapHeight * modelData.resolution * root.pixelsPerMeter
            source: modelData.hasMap ? ("image://ahmap/" + modelData.vehicleNamespace + "/" + modelData.mapId) : ""
          }
        }
      }

      Text {
        anchors.centerIn: parent
        visible: root.bounds.drawn === 0
        text: "No map to show"
        color: root.mutedTextColor
        font.pixelSize: root.noteSize
      }
    }
  }
}
