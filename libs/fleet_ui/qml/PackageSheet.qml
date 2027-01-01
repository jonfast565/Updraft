pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T
import Updraft.Style
import Updraft.Fleet.Catalog

// A package of the catalogue on three pages: what people read, who gets it, and what it may run.
USheet {
    id: sheet
    required property PackageForm form
    readonly property int most: (T.Overlay.overlay?.height ?? 720) - 190
    readonly property var said: form.values
    readonly property var wrong: form.problems
    objectName: "packageSheet"
    title: form.existing ? qsTr("Edit package") : qsTr("Offer a package")
    width: Math.min(620, (T.Overlay.overlay?.width ?? 660) - 40)
    stays: true
    verb: form.verb
    ready: form.whyNot === ""
    why: form.whyNot
    first: form.existing || said.id !== "" ? named : product
    onSubmitted: form.save()
    onClosed: form.close()
    Connections {
        target: sheet.form
        function onAsked(): void {
            flick.contentY = 0;
            sheet.open();
        }
        function onFinished(): void {
            sheet.close();
        }
    }
    component Line: FormField {
        id: one
        property string part
        property string example
        property alias input: typed
        width: parent?.width ?? 0
        problem: sheet.wrong[part] ?? ""
        UField {
            id: typed
            objectName: one.part
            width: parent.width
            text: sheet.said[one.part] ?? ""
            placeholderText: one.example
            wrong: one.problem !== ""
            Accessible.name: one.label
            onTextEdited: sheet.form.set(one.part, text)
        }
    }
    component Lines: FormField {
        id: several
        property string part
        property string example
        width: parent?.width ?? 0
        problem: sheet.wrong[part] ?? ""
        UArea {
            objectName: several.part
            width: parent.width
            text: sheet.said[several.part] ?? ""
            wrong: several.problem !== ""
            Accessible.name: several.label
            onTextChanged: {
                if (activeFocus) {
                    sheet.form.set(several.part, text);
                }
            }
        }
    }
    component Way: UCheck {
        property string part
        objectName: part
        width: parent?.width ?? 0
        on: sheet.said[part] ?? false
        onClicked: sheet.form.set(part, !on)
    }
    UChoice {
        objectName: "packagePages"
        name: qsTr("Package")
        options: [qsTr("About"), qsTr("Who gets it"), qsTr("May run")]
        current: sheet.form.page
        onPicked: index => sheet.form.page = index
    }
    Flickable {
        id: flick
        width: parent.width
        height: Math.min(contentHeight, sheet.most)
        contentHeight: pages.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        T.ScrollBar.vertical: UScroll {}
        Column {
            id: pages
            width: parent.width - (sheet.most < 470 ? 12 : 2)
            Column {
                visible: sheet.form.page === PackageForm.About
                width: parent.width
                spacing: 8
                Row {
                    width: parent.width
                    spacing: 12
                    FormField {
                        width: (parent.width - 12) / 2
                        label: qsTr("Product")
                        problem: sheet.wrong.id ?? ""
                        hint: sheet.form.existing ? qsTr("Stays as it is.") : ""
                        SuggestField {
                            id: product
                            objectName: "id"
                            width: parent.width
                            enabled: !sheet.form.existing
                            name: qsTr("Product")
                            placeholder: qsTr("As its releases call it")
                            options: sheet.form.existing ? [] : sheet.form.ids
                            text: sheet.said.id ?? ""
                            wrong: sheet.wrong.id !== undefined
                            onEdited: text => sheet.form.set("id", text)
                        }
                    }
                    Line {
                        id: called
                        width: (parent.width - 12) / 2
                        part: "name"
                        label: qsTr("Name")
                    }
                }
                Row {
                    width: parent.width
                    spacing: 12
                    UMark {
                        id: shown
                        width: 48
                        height: 48
                        picture: sheet.form.picture
                        name: sheet.said.name ?? ""
                        hue: 0
                        glyph: UIcon.Package
                    }
                    FormField {
                        width: parent.width - 60
                        label: qsTr("Picture")
                        problem: sheet.form.pictureProblem
                        Row {
                            spacing: 8
                            UButton {
                                objectName: "choosePicture"
                                text: qsTr("Choose…")
                                Accessible.name: qsTr("Choose a picture")
                                onClicked: sheet.form.choosePicture()
                            }
                            UButton {
                                objectName: "removePicture"
                                visible: sheet.form.pictured
                                kind: "quiet"
                                text: qsTr("Remove")
                                Accessible.name: qsTr("Remove the picture")
                                onClicked: sheet.form.removePicture()
                            }
                            UInfo {
                                about: qsTr("the picture")
                                words: qsTr("A PNG, or a Mac or Windows program to take it from. Smaller copies are made for old systems.")
                            }
                        }
                    }
                }
                Line {
                    part: "summary"
                    label: qsTr("Summary")
                    example: qsTr("What it is, in one line")
                }
                Row {
                    width: parent.width
                    spacing: 12
                    FormField {
                        width: (parent.width - 12) / 2
                        label: qsTr("Category")
                        USelect {
                            objectName: "category"
                            width: parent.width
                            model: sheet.form.categories
                            currentIndex: sheet.form.category
                            Accessible.name: qsTr("Category")
                            onActivated: index => sheet.form.category = index
                        }
                    }
                    Line {
                        width: (parent.width - 12) / 2
                        part: "tags"
                        label: qsTr("Tags")
                        example: qsTr("editor, office")
                    }
                }
                Row {
                    width: parent.width
                    spacing: 12
                    Line {
                        width: (parent.width - 12) / 2
                        part: "publisher"
                        label: qsTr("Publisher")
                    }
                    Line {
                        width: (parent.width - 12) / 2
                        part: "homepage"
                        label: qsTr("Website")
                        example: qsTr("Its web address")
                    }
                }
                Lines {
                    part: "description"
                    label: qsTr("Description")
                }
            }
            Column {
                visible: sheet.form.page === PackageForm.Who
                width: parent.width
                spacing: 8
                Way {
                    part: "listed"
                    text: qsTr("People see it and can install it")
                    info: qsTr("On: the package shows under Software in Updraft on the machines chosen below, and people can install it themselves. Off: nobody there sees it, and it comes only when you send or assign it.")
                    article: "offer-a-package"
                }
                Way {
                    part: "approval"
                    text: qsTr("They have to ask first")
                    enabled: sheet.said.listed ?? false
                }
                Way {
                    part: "removable"
                    text: qsTr("They can remove it")
                }
                PickList {
                    objectName: "audience"
                    width: parent.width
                    label: qsTr("Only for these groups and categories")
                    hint: qsTr("None: everyone.")
                    problem: typedProblem !== "" ? typedProblem : sheet.wrong.audience ?? ""
                    model: sheet.form.audience
                }
                PickList {
                    objectName: "platforms"
                    width: parent.width
                    label: qsTr("Only on these platforms")
                    hint: qsTr("None: all.")
                    problem: typedProblem !== "" ? typedProblem : sheet.wrong.platforms ?? ""
                    model: sheet.form.platforms
                }
            }
            Column {
                visible: sheet.form.page === PackageForm.Source
                width: parent.width
                spacing: 8
                Item {
                    width: parent.width
                    height: Theme.control
                    UChoice {
                        id: kinds
                        objectName: "packageKind"
                        name: qsTr("Comes from")
                        options: [qsTr("Releases"), qsTr("Package manager")]
                        current: sheet.form.kind
                        onPicked: index => sheet.form.kind = index
                    }
                    UInfo {
                        anchors {
                            left: kinds.right
                            leftMargin: 4
                            verticalCenter: parent.verticalCenter
                        }
                        about: qsTr("what it may run")
                        article: "offer-a-package"
                        words: qsTr("Here you say what may be installed under this name: releases of your own, a vendor's installer from servers you name, or packages of the system's package manager. Machines install nothing that no person approved this way. The server can't approve it for you: your approval key does.")
                    }
                }
                Column {
                    visible: sheet.form.kind === PackageForm.Release
                    width: parent.width
                    spacing: 8
                    Item {
                        visible: sheet.form.place === PackageForm.Server
                        width: parent.width
                        height: Theme.control
                        UChoice {
                            id: origins
                            objectName: "packageOrigin"
                            name: qsTr("Releases")
                            options: [qsTr("Uploaded"), qsTr("GitHub releases")]
                            current: sheet.form.origin
                            onPicked: index => sheet.form.origin = index
                        }
                        UInfo {
                            anchors {
                                left: origins.right
                                leftMargin: 4
                                verticalCenter: parent.verticalCenter
                            }
                            about: qsTr("where releases come from")
                            article: "github-releases"
                            words: qsTr("Uploaded: you or the packager put each release on the fleet server. GitHub releases: the server looks there by itself and fetches each new one that is approved. Machines get both from the fleet server, and a new version reaches them only when you roll it out.")
                        }
                    }
                    FormField {
                        visible: sheet.form.named
                        width: parent.width
                        label: qsTr("GitHub repository")
                        problem: sheet.wrong.repo ?? ""
                        SuggestField {
                            objectName: "repo"
                            width: parent.width
                            name: qsTr("GitHub repository")
                            placeholder: qsTr("owner/name")
                            options: sheet.form.repositories
                            text: sheet.said.repo ?? ""
                            wrong: sheet.wrong.repo !== undefined
                            onEdited: text => sheet.form.set("repo", text)
                        }
                    }
                    Way {
                        part: "vendor"
                        text: qsTr("The vendor's own installer may run")
                        hint: qsTr("It can do anything on the machine")
                    }
                    Lines {
                        visible: sheet.said.vendor ?? false
                        part: "hosts"
                        label: qsTr("Download from these servers")
                        hint: qsTr("One in each line, such as dl.example.com")
                    }
                    Lines {
                        visible: sheet.said.vendor ?? false
                        part: "licenses"
                        label: qsTr("Licences you accept for everyone")
                        hint: qsTr("One in each line, as the release names it")
                    }
                }
                Grid {
                    visible: sheet.form.kind === PackageForm.System
                    width: parent.width
                    columns: 2
                    columnSpacing: 12
                    rowSpacing: 8
                    Repeater {
                        model: sheet.form.managers
                        FormField {
                            id: inManager
                            required property string modelData
                            width: (pages.width - 12) / 2
                            label: qsTr("Its name in %1").arg(modelData)
                            problem: sheet.wrong[modelData] ?? ""
                            SuggestField {
                                objectName: inManager.modelData
                                width: parent.width
                                name: inManager.label
                                options: sheet.form.known
                                text: sheet.said[inManager.modelData] ?? ""
                                wrong: inManager.problem !== ""
                                onEdited: text => sheet.form.set(inManager.modelData, text)
                            }
                        }
                    }
                }
            }
        }
    }
    UText {
        objectName: "packageRefused"
        width: parent.width
        visible: text !== ""
        text: sheet.form.refused
        color: Theme.tones[5]
        Accessible.role: Accessible.AlertMessage
        Accessible.name: text
    }
    readonly property Item named: called.input
}
