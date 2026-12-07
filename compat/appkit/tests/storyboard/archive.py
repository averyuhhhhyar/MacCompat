# SPDX-License-Identifier: GPL-3.0-or-later
"""Write original keyed nib graphs with the relationships of a compiled storyboard."""

from pathlib import Path
import plistlib
import sys


class Nib:
    def __init__(self):
        self.objects = ["$null"]
        self.classes = {}
        self.root = self.object("NSCustomObject", NSClassName=self.add("NSObject"))
        self.connections = []
        self.children = []

    def add(self, value):
        index = len(self.objects)
        self.objects.append(value)
        return plistlib.UID(index)

    def object(self, kind, **fields):
        if kind not in self.classes:
            self.classes[kind] = self.add({"$classname": kind, "$classes": [kind, "NSObject"]})
        return self.add({"$class": self.classes[kind], **fields})

    def array(self, items):
        return self.object("NSArray", **{"NS.objects": items})

    def outlet(self, source, label, destination):
        self.connections.append(self.object("NSNibOutletConnector", NSSource=source,
                                            NSLabel=self.add(label), NSDestination=destination))

    def write(self, dest):
        keys = [obj for obj, _ in self.children]
        values = [parent for _, parent in self.children]
        root = self.object("NSIBObjectData", NSRoot=self.root,
                           NSObjectsKeys=self.array(keys), NSObjectsValues=self.array(values),
                           NSConnections=self.array(self.connections))
        dest.write_bytes(plistlib.dumps({"$archiver": "NSKeyedArchiver", "$version": 100000,
                                         "$objects": self.objects, "$top": {"IB.objectdata": root}},
                                        fmt=plistlib.FMT_BINARY))


def create(directory, mode):
    manifest = {"NSStoryboardVersion": 1, "NSStoryboardMainMenu": "app",
                "NSStoryboardDesignatedEntryPointIdentifier": "initial",
                "NSViewControllerIdentifiersToNibNames": {"app": "Menu", "initial": "Window"}}
    if mode == "duplicate":
        manifest["NSViewControllerIdentifiersToNibNames"]["initial"] = "Menu"
    if mode == "traversal":
        manifest["NSViewControllerIdentifiersToNibNames"]["initial"] = "../Window"
    if mode == "binary-cycle":
        manifest["cycle"] = manifest
    if mode == "duplicate-key":
        manifest["key-a"] = manifest["key-b"] = 0
    encoded = plistlib.dumps(manifest, fmt=plistlib.FMT_BINARY)
    if mode == "duplicate-key":
        encoded = encoded.replace(b"key-b", b"key-a")
    (directory / "Info.plist").write_bytes(encoded)

    menu = Nib()
    delegate = menu.object("NSClassSwapper", NSInitializeWithInit=True,
                           NSOriginalClassName=menu.add("NSObject"), NSClassName=menu.add("SceneDelegate"))
    about = menu.object("NSMenuItem", NSTitle=menu.add("About Fixture"), NSKeyEquiv=menu.add(""))
    fixture_menu = menu.object("NSMenu", NSTitle=menu.add("Fixture"), NSMenuItems=menu.array([about]))
    menu.children = [(delegate, menu.root), (fixture_menu, menu.root), (about, fixture_menu)]
    menu.outlet(menu.root, "delegate", delegate)
    menu.outlet(delegate, "fixtureMenu", fixture_menu)
    menu.outlet(delegate, "aboutMenuItem", about)
    menu.write(directory / "Menu.nib")

    scene = Nib()
    window_class = "SceneWrappingWindow" if mode == "custom-window" else "NSWindow"
    template = scene.object("NSWindowTemplate", NSWindowClass=scene.add(window_class),
                            NSWindowStyleMask=15, NSWindowBacking=2,
                            NSWindowTitle=scene.add("Storyboard fixture"),
                            NSWindowRect=scene.add("{{100, 100}, {320, 180}}"))
    view_controller = scene.object("NSClassSwapper", NSClassName=scene.add("SceneViewController"),
                                   NSOriginalClassName=scene.add("NSViewController"),
                                   NSNibName=scene.add("Window" if mode == "cycle" else "Content"))
    external = scene.object("NSMutableDictionary", **{"NS.keys": [scene.add("upstream")],
                                                       "NS.objects": [view_controller]})
    scene.objects[view_controller.data]["NSExternalObjectsTableForViewLoading"] = external
    window_controller = scene.object("NSWindowController", IBWindowTemplate=template,
                                     IBWindowTemplateContentViewController=view_controller)
    scene.children = [(window_controller, scene.root), (template, window_controller),
                      (view_controller, template)]
    scene.outlet(scene.root, "sceneController", window_controller)
    scene.outlet(window_controller, "window", template)
    scene.connections.append(scene.object("NSIBUserDefinedRuntimeAttributesConnector",
                                          NSObject=template, NSKeyPaths=scene.array([scene.add("contentViewController")]),
                                          NSValues=scene.array([view_controller])))
    scene.write(directory / "Window.nib")

    view = Nib()
    owner = view.object("NSNibExternalObjectPlaceholder",
                        NSExternalObjectPlaceholderIdentifier=view.add("other" if mode == "unresolved" else "upstream"))
    child = view.object("NSView", NSFrame=view.add("{{7, 9}, {30, 40}}"),
                        NSReuseIdentifierKey=view.add("nested-content"))
    root = view.object("NSView", NSFrameSize=view.add("{320, 180}"), NSSubviews=view.array([child]))
    if mode == "view-cycle":
        view.objects[child.data]["NSSubviews"] = view.array([root])
    view.children = [(root, view.root), (child, root), (owner, view.root)]
    view.outlet(view.root, "view", root)
    view.outlet(owner, "missing" if mode == "outlet" else "sample", child)
    if mode == "double-outlet":
        view.outlet(owner, "sample", child)
    if mode == "aliased-outlet":
        alias = view.object("NSNibExternalObjectPlaceholder",
                            NSExternalObjectPlaceholderIdentifier=view.add("upstream"))
        view.outlet(alias, "sample", root)
    view.write(directory / "Content.nib")


create(Path(sys.argv[1]), sys.argv[2])
