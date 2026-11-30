pragma Singleton

import QtQuick
import Quickshell
import Hematite.Fount

Singleton {
    id: root

    property alias client: fountClient
    property alias query: fountClient.query
    property alias limit: fountClient.limit
    property alias connected: fountClient.connected
    property alias results: fountClient.results

    function search(text) {
        fountClient.search(text);
    }

    function refresh() {
        fountClient.refresh();
    }

    function launch(id, execute = true) {
        fountClient.launch(id, execute);
    }

    function launchIndex(index, execute = true) {
        fountClient.launchIndex(index, execute);
    }

    function reload() {
        fountClient.reload();
    }

    function ping() {
        fountClient.ping();
    }

    FountClient {
        id: fountClient
    }
}
