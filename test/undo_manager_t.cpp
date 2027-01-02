/*
 *    Copyright 2014, 2027 Kai Pastor
 *    Copyright 2026 Matthias Kühlewein
 *
 *    This file is part of OpenOrienteering.
 *
 *    OpenOrienteering is free software: you can redistribute it and/or modify
 *    it under the terms of the GNU General Public License as published by
 *    the Free Software Foundation, either version 3 of the License, or
 *    (at your option) any later version.
 *
 *    OpenOrienteering is distributed in the hope that it will be useful,
 *    but WITHOUT ANY WARRANTY; without even the implied warranty of
 *    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *    GNU General Public License for more details.
 *
 *    You should have received a copy of the GNU General Public License
 *    along with OpenOrienteering.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "undo_manager_t.h"

#include <algorithm>
#include <initializer_list>
#include <memory>

#include <QtGlobal>
#include <QtTest>
#include <QApplication>
#include <QBuffer>
#include <QEvent>
#include <QDialog>
#include <QIODevice>
#include <QTimer>

#include "core/map.h"
#include "core/objects/object.h"
#include "core/symbols/point_symbol.h"
#include "fileformats/file_import_export.h"
#include "fileformats/xml_file_format.h"
#include "undo/object_undo.h"
#include "undo/undo.h"
#include "undo/undo_manager.h"


using namespace OpenOrienteering;

namespace
{
	/**
	 * Automatically "accept" dialogs as soon as they are shown.
	 */
	class DialogAcceptHelper : public QObject
	{
	public:
		bool eventFilter(QObject* object, QEvent* event) override
		{
		    if (event->type() == QEvent::Show && object->isWidgetType())
			{
				auto* dialog = qobject_cast<QDialog*>(object);
				if (dialog)
					QTimer::singleShot(0, dialog, &QDialog::accept);
			}
			return QObject::eventFilter(object, event);
		}
	};
	
	bool saveAndLoadMap(const Map& input, Map& out)
	{
		XMLFileFormat format;
		auto exporter = format.makeExporter({}, &input, nullptr);
		auto importer = format.makeImporter({}, &out, nullptr);
		if (exporter && importer)
		{
			QBuffer buffer;
			exporter->setDevice(&buffer);
			importer->setDevice(&buffer);
			if (buffer.open(QIODevice::ReadWrite)
				&& exporter->doExport()
				&& buffer.seek(0)
				&& importer->doImport())
			{
				return true;  // success
			}
		}
		out.reset();  // failure
		return false;
	}
}


// test
void UndoManagerTest::testUndoRedo()
{
	Map* const map = nullptr;
	UndoManager undo_manager(map);
	connect(&undo_manager, &UndoManager::loadedChanged,  this, &UndoManagerTest::loadedChanged);
	connect(&undo_manager, &UndoManager::cleanChanged,   this, &UndoManagerTest::cleanChanged);
	connect(&undo_manager, &UndoManager::canRedoChanged, this, &UndoManagerTest::canRedoChanged);
	connect(&undo_manager, &UndoManager::canUndoChanged, this, &UndoManagerTest::canUndoChanged);
	
	undo_manager.setClean();
	QVERIFY(undo_manager.isClean());
	QVERIFY(!undo_manager.canRedo());
	QVERIFY(!undo_manager.canUndo());
	
	undo_manager.setLoaded();
	QVERIFY(undo_manager.isLoaded());
	
	// State: [loaded,clean,current]:EOL
	
	// Add undo step A
	resetAllChanged();
	undo_manager.push(std::unique_ptr<UndoStep>(new NoOpUndoStep(map, true)));
	
	// State: [current, loaded]:A, [clean]:EOL
	QVERIFY(loaded_changed);
	QVERIFY(!loaded);
	QVERIFY(!undo_manager.isLoaded());
	QVERIFY(clean_changed);
	QVERIFY(!clean);
	QVERIFY(!undo_manager.isClean());
	QVERIFY(can_undo_changed);
	QVERIFY(can_undo);
	QVERIFY(undo_manager.canUndo());
	QVERIFY(!can_redo_changed);
	QVERIFY(!undo_manager.canRedo());
	
	// Add undo step B
	resetAllChanged();
	undo_manager.push(std::unique_ptr<UndoStep>(new NoOpUndoStep(map, true)));
	
	// State: [loaded,clean]:A, B, [current]:EOL
	QVERIFY(!loaded_changed);
	QVERIFY(!undo_manager.isLoaded());
	QVERIFY(!clean_changed);
	QVERIFY(!undo_manager.isClean());
	QVERIFY(!can_undo_changed);
	QVERIFY(undo_manager.canUndo());
	QVERIFY(!can_redo_changed);
	QVERIFY(!undo_manager.canRedo());
	
	// Perform undo
	resetAllChanged();
	QVERIFY(undo_manager.undo());
	
	// State: [loaded,clean]:A, [current]:B, EOL
	QVERIFY(!loaded_changed);
	QVERIFY(!undo_manager.isLoaded());
	QVERIFY(!clean_changed);
	QVERIFY(!undo_manager.isClean());
	QVERIFY(!can_undo_changed);
	QVERIFY(undo_manager.canUndo());
	QVERIFY(can_redo_changed);
	QVERIFY(can_redo);
	QVERIFY(undo_manager.canRedo());
	
	// Perform another undo
	resetAllChanged();
	QVERIFY(undo_manager.undo());
	
	// State: [loaded,clean,current]:A, B, EOL
	QVERIFY(loaded_changed);
	QVERIFY(loaded);
	QVERIFY(undo_manager.isLoaded());
	QVERIFY(clean_changed);
	QVERIFY(clean);
	QVERIFY(undo_manager.isClean());
	QVERIFY(can_undo_changed);
	QVERIFY(!can_undo);
	QVERIFY(!undo_manager.canUndo());
	QVERIFY(!can_redo_changed);
	QVERIFY(undo_manager.canRedo());
	
	// Perform redo
	resetAllChanged();
	QVERIFY(undo_manager.redo());
	
	// State: [loaded,clean]:A, [current]:B, EOL
	QVERIFY(loaded_changed);
	QVERIFY(!loaded);
	QVERIFY(!undo_manager.isLoaded());
	QVERIFY(clean_changed);
	QVERIFY(!clean);
	QVERIFY(!undo_manager.isClean());
	QVERIFY(can_undo_changed);
	QVERIFY(can_undo);
	QVERIFY(undo_manager.canUndo());
	QVERIFY(!can_redo_changed);
	QVERIFY(undo_manager.canRedo());
	
	// Mark as clean
	resetAllChanged();
	undo_manager.setClean();
	
	// State: [loaded]:A, [clean,current]:B, EOL
	QVERIFY(clean_changed);
	QVERIFY(clean);
	QVERIFY(undo_manager.isClean());
	QVERIFY(!can_undo_changed);
	QVERIFY(!can_redo_changed);
	
	// Add undo step C
	resetAllChanged();
	undo_manager.push(std::unique_ptr<UndoStep>(new NoOpUndoStep(map, true)));
	
	// State: [loaded]:A, [clean]:B, [current]:C, EOL
	QVERIFY(!loaded_changed);
	QVERIFY(!undo_manager.isLoaded());
	QVERIFY(clean_changed);
	QVERIFY(!clean);
	QVERIFY(!undo_manager.isClean());
	QVERIFY(!can_undo_changed);
	QVERIFY(undo_manager.canUndo());
	QVERIFY(can_redo_changed);
	QVERIFY(!can_redo);
	QVERIFY(!undo_manager.canRedo());
	
	// Perform undo
	resetAllChanged();
	QVERIFY(undo_manager.undo());
	
	// State: [loaded]:A, [clean,current]:B, C, EOL
	QVERIFY(!loaded_changed);
	QVERIFY(!undo_manager.isLoaded());
	QVERIFY(clean_changed);
	QVERIFY(clean);
	QVERIFY(undo_manager.isClean());
	QVERIFY(!can_undo_changed);
	QVERIFY(undo_manager.canUndo());
	QVERIFY(can_redo_changed);
	QVERIFY(can_redo);
	QVERIFY(undo_manager.canRedo());
	
	// Perform another undo
	resetAllChanged();
	QVERIFY(undo_manager.undo());
	
	// State: [loaded,current]:A, [clean]:B, C, EOL
	QVERIFY(loaded_changed);
	QVERIFY(loaded);
	QVERIFY(undo_manager.isLoaded());
	QVERIFY(clean_changed);
	QVERIFY(!clean);
	QVERIFY(!undo_manager.isClean());
	QVERIFY(can_undo_changed);
	QVERIFY(!can_undo);
	QVERIFY(!undo_manager.canUndo());
	QVERIFY(!can_redo_changed);
	QVERIFY(undo_manager.canRedo());
	
	// Add undo step D: clean state now no longer reachable
	resetAllChanged();
	undo_manager.push(std::unique_ptr<UndoStep>(new NoOpUndoStep(map, true)));
	
	// State: [loaded,current]:D, EOL [clean:invalid]
	QVERIFY(loaded_changed);
	QVERIFY(!loaded);
	QVERIFY(!undo_manager.isLoaded());
	QVERIFY(!clean_changed);
	QVERIFY(!undo_manager.isClean());
	QVERIFY(can_undo_changed);
	QVERIFY(can_undo);
	QVERIFY(undo_manager.canUndo());
	QVERIFY(can_redo_changed);
	QVERIFY(!can_redo);
	QVERIFY(!undo_manager.canRedo());
}

void UndoManagerTest::resetAllChanged()
{
	loaded_changed   = false;
	clean_changed    = false;
	can_undo_changed = false;
	can_redo_changed = false;
}

// slot
void UndoManagerTest::loadedChanged(bool loaded)
{
	this->loaded = loaded;
	this->loaded_changed = true;
}

// slot
void UndoManagerTest::cleanChanged(bool clean)
{
	this->clean = clean;
	this->clean_changed = true;
}

// slot
void UndoManagerTest::canUndoChanged(bool can_undo)
{
	this->can_undo = can_undo;
	this->can_undo_changed = true;
}

// slot
void UndoManagerTest::canRedoChanged(bool can_redo)
{
	this->can_redo = can_redo;
	this->can_redo_changed = true;
}


#if !defined(__MINGW32__)
// test
void UndoManagerTest::testSaveAndLoad()
{
	DialogAcceptHelper closeUndoMessageBoxes;
	qApp->installEventFilter(&closeUndoMessageBoxes);
	connect(&closeUndoMessageBoxes, &QObject::destroyed, [&closeUndoMessageBoxes]() {
		qApp->removeEventFilter(&closeUndoMessageBoxes);
	});
	
	Map map;
	
	auto point_symbol = new PointSymbol();
	point_symbol->setRotatable(true);
	map.addSymbol(point_symbol, 0);
	
	// tracking individual object via marker properties
	constexpr double OBJECT_1 = 1.0;
	constexpr double OBJECT_2 = 2.0;
	constexpr double OBJECT_3 = 3.0;
	auto existsObject = [](Map const& map, double marker) { 
		return map.existsObject([marker](auto const* o) {
			return qFuzzyCompare(o->getRotation(), marker);
		});
	};
	auto addObject = [&point_symbol, &existsObject](Map& map, double marker)
	{
		QVERIFY(!existsObject(map, marker));
		auto object = new PointObject(point_symbol);
		object->setRotation(marker);
		auto undo_step = new DeleteObjectsUndoStep(&map);
		map.addObject(object);
		undo_step->addObject(map.getCurrentPart()->findObjectIndex(object));
		map.push(undo_step);
	};
	
	// original map: undo manager of size 2
	map.undoManager().clear();
	map.undoManager().setUndoRedoLimit(2);
	QCOMPARE(map.undoManager().undoRedoLimit(), 2);
	
	// two objects, single undo/redo
	addObject(map, OBJECT_1);
	addObject(map, OBJECT_2);
	QCOMPARE(map.getNumObjects(), 2);
	QVERIFY(existsObject(map, OBJECT_1));
	QVERIFY(existsObject(map, OBJECT_2));
	QVERIFY(map.undoManager().canUndo());
	QVERIFY(!map.undoManager().canRedo());
	QCOMPARE(map.undoManager().undoStepCount(), 2);
	QCOMPARE(map.undoManager().redoStepCount(), 0);
	
	QVERIFY(map.undoManager().undo());
	QCOMPARE(map.getNumObjects(), 1);
	QVERIFY(existsObject(map, OBJECT_1));
	QVERIFY(!existsObject(map, OBJECT_2));
	QVERIFY(map.undoManager().canUndo());
	QVERIFY(map.undoManager().canRedo());
	QCOMPARE(map.undoManager().undoStepCount(), 1);
	QCOMPARE(map.undoManager().redoStepCount(), 1);
	
	QVERIFY(map.undoManager().redo());
	QCOMPARE(map.getNumObjects(), 2);
	QVERIFY(existsObject(map, OBJECT_1));
	QVERIFY(existsObject(map, OBJECT_2));
	QVERIFY(map.undoManager().canUndo());
	QVERIFY(!map.undoManager().canRedo());
	QCOMPARE(map.undoManager().undoStepCount(), 2);
	QCOMPARE(map.undoManager().redoStepCount(), 0);
	
	// three objects, maximum undo/redo
	addObject(map, OBJECT_3);
	QCOMPARE(map.getNumObjects(), 3);
	QVERIFY(existsObject(map, OBJECT_1));
	QVERIFY(existsObject(map, OBJECT_2));
	QVERIFY(existsObject(map, OBJECT_3));
	QVERIFY(map.undoManager().canUndo());
	QVERIFY(!map.undoManager().canRedo());
	QCOMPARE(map.undoManager().undoStepCount(), 2);
	QCOMPARE(map.undoManager().redoStepCount(), 0);
	
	while (map.undoManager().canUndo())
		map.undoManager().undo();
	QCOMPARE(map.getNumObjects(), 1);
	QVERIFY(existsObject(map, OBJECT_1));
	QVERIFY(!existsObject(map, OBJECT_2));
	QVERIFY(!existsObject(map, OBJECT_3));
	QVERIFY(!map.undoManager().canUndo());
	QVERIFY(map.undoManager().canRedo());
	QCOMPARE(map.undoManager().undoStepCount(), 0);
	QCOMPARE(map.undoManager().redoStepCount(), 2);
	
	while (map.undoManager().canRedo())
		map.undoManager().redo();
	QCOMPARE(map.getNumObjects(), 3);
	QVERIFY(existsObject(map, OBJECT_1));
	QVERIFY(existsObject(map, OBJECT_2));
	QVERIFY(existsObject(map, OBJECT_3));
	QVERIFY(map.undoManager().canUndo());
	QVERIFY(!map.undoManager().canRedo());
	QCOMPARE(map.undoManager().undoStepCount(), 2);
	QCOMPARE(map.undoManager().redoStepCount(), 0);
	
	{
		// 2 undo steps
		// save and load cycle with same configuration
		QCOMPARE(map.undoManager().undoRedoLimit(), 2);
		Map reloaded_map;
		reloaded_map.undoManager().setUndoRedoLimit(2);
		QCOMPARE(reloaded_map.undoManager().undoRedoLimit(), 2);
		
		QVERIFY(saveAndLoadMap(map, reloaded_map));
		QCOMPARE(reloaded_map.getNumObjects(), 3);
		QVERIFY(existsObject(reloaded_map, OBJECT_1));
		QVERIFY(existsObject(reloaded_map, OBJECT_2));
		QVERIFY(existsObject(reloaded_map, OBJECT_3));
		QVERIFY(reloaded_map.undoManager().canUndo());
		QVERIFY(!reloaded_map.undoManager().canRedo());
		QCOMPARE(reloaded_map.undoManager().undoStepCount(), 2);
		QCOMPARE(reloaded_map.undoManager().redoStepCount(), 0);
		
		QVERIFY(reloaded_map.undoManager().undo());
		QCOMPARE(reloaded_map.getNumObjects(), 2);
		QVERIFY(existsObject(reloaded_map, OBJECT_1));
		QVERIFY(existsObject(reloaded_map, OBJECT_2));
		QVERIFY(!existsObject(reloaded_map, OBJECT_3));
		QVERIFY(reloaded_map.undoManager().canUndo());
		QVERIFY(reloaded_map.undoManager().canRedo());
		QCOMPARE(reloaded_map.undoManager().undoStepCount(), 1);
		QCOMPARE(reloaded_map.undoManager().redoStepCount(), 1);
		
		QVERIFY(reloaded_map.undoManager().undo());
		QCOMPARE(reloaded_map.getNumObjects(), 1);
		QVERIFY(existsObject(reloaded_map, OBJECT_1));
		QVERIFY(!existsObject(reloaded_map, OBJECT_2));
		QVERIFY(!existsObject(reloaded_map, OBJECT_3));
		QVERIFY(!reloaded_map.undoManager().canUndo());
		QVERIFY(reloaded_map.undoManager().canRedo());
		QCOMPARE(reloaded_map.undoManager().undoStepCount(), 0);
		QCOMPARE(reloaded_map.undoManager().redoStepCount(), 2);
	}
	
	{
		// save and load cycle from map with 2 undo steps
		// into map with undo manager of size 1
		QCOMPARE(map.undoManager().undoRedoLimit(), 2);
		Map reloaded_map;
		reloaded_map.undoManager().setUndoRedoLimit(1);
		QCOMPARE(reloaded_map.undoManager().undoRedoLimit(), 1);
		
		QVERIFY(saveAndLoadMap(map, reloaded_map));
		QCOMPARE(reloaded_map.getNumObjects(), 3);
		QVERIFY(existsObject(reloaded_map, OBJECT_1));
		QVERIFY(existsObject(reloaded_map, OBJECT_2));
		QVERIFY(existsObject(reloaded_map, OBJECT_3));
		QVERIFY(reloaded_map.undoManager().canUndo());
		QVERIFY(!reloaded_map.undoManager().canRedo());
		QCOMPARE(reloaded_map.undoManager().undoStepCount(), 1);
		QCOMPARE(reloaded_map.undoManager().redoStepCount(), 0);
		
		QVERIFY(reloaded_map.undoManager().undo());
		QCOMPARE(reloaded_map.getNumObjects(), 2);
		QVERIFY(existsObject(reloaded_map, OBJECT_1));
		QVERIFY(existsObject(reloaded_map, OBJECT_2));
		QVERIFY(!existsObject(reloaded_map, OBJECT_3));
		QVERIFY(!reloaded_map.undoManager().canUndo());
		QVERIFY(reloaded_map.undoManager().canRedo());
		QCOMPARE(reloaded_map.undoManager().undoStepCount(), 0);
		QCOMPARE(reloaded_map.undoManager().redoStepCount(), 1);
		
		QVERIFY(!reloaded_map.undoManager().undo());
		QCOMPARE(reloaded_map.getNumObjects(), 2);
		QVERIFY(existsObject(reloaded_map, OBJECT_1));
		QVERIFY(existsObject(reloaded_map, OBJECT_2));
		QVERIFY(!existsObject(reloaded_map, OBJECT_3));
		QVERIFY(!reloaded_map.undoManager().canUndo());
		QVERIFY(reloaded_map.undoManager().canRedo());
		QCOMPARE(reloaded_map.undoManager().undoStepCount(), 0);
		QCOMPARE(reloaded_map.undoManager().redoStepCount(), 1);
	}
	
	while (map.undoManager().canUndo())
		map.undoManager().undo();
	QCOMPARE(map.getNumObjects(), 1);
	QVERIFY(existsObject(map, OBJECT_1));
	QVERIFY(!existsObject(map, OBJECT_2));
	QVERIFY(!existsObject(map, OBJECT_3));
	QVERIFY(!map.undoManager().canUndo());
	QVERIFY(map.undoManager().canRedo());
	QCOMPARE(map.undoManager().undoStepCount(), 0);
	QCOMPARE(map.undoManager().redoStepCount(), 2);
	
	{
		// 2 redo steps
		// save and load cycle with same configuration
		QCOMPARE(map.undoManager().undoRedoLimit(), 2);
		Map reloaded_map;
		reloaded_map.undoManager().setUndoRedoLimit(2);
		QCOMPARE(reloaded_map.undoManager().undoRedoLimit(), 2);
		
		QVERIFY(saveAndLoadMap(map, reloaded_map));
		QCOMPARE(reloaded_map.getNumObjects(), 1);
		QVERIFY(existsObject(reloaded_map, OBJECT_1));
		QVERIFY(!existsObject(reloaded_map, OBJECT_2));
		QVERIFY(!existsObject(reloaded_map, OBJECT_3));
		QVERIFY(!reloaded_map.undoManager().canUndo());
		QVERIFY(reloaded_map.undoManager().canRedo());
		QCOMPARE(reloaded_map.undoManager().undoStepCount(), 0);
		QCOMPARE(reloaded_map.undoManager().redoStepCount(), 2);
		
		QVERIFY(reloaded_map.undoManager().redo());
		QCOMPARE(reloaded_map.getNumObjects(), 2);
		QVERIFY(existsObject(reloaded_map, OBJECT_1));
		QVERIFY(existsObject(reloaded_map, OBJECT_2));
		QVERIFY(!existsObject(reloaded_map, OBJECT_3));
		QVERIFY(reloaded_map.undoManager().canUndo());
		QVERIFY(reloaded_map.undoManager().canRedo());
		QCOMPARE(reloaded_map.undoManager().undoStepCount(), 1);
		QCOMPARE(reloaded_map.undoManager().redoStepCount(), 1);
		
		QVERIFY(reloaded_map.undoManager().redo());
		QCOMPARE(reloaded_map.getNumObjects(), 3);
		QVERIFY(existsObject(reloaded_map, OBJECT_1));
		QVERIFY(existsObject(reloaded_map, OBJECT_2));
		QVERIFY(existsObject(reloaded_map, OBJECT_3));
		QVERIFY(reloaded_map.undoManager().canUndo());
		QVERIFY(!reloaded_map.undoManager().canRedo());
		QCOMPARE(reloaded_map.undoManager().undoStepCount(), 2);
		QCOMPARE(reloaded_map.undoManager().redoStepCount(), 0);
	}
	
	{
		// 2 redo steps
		// save and load cycle into map with undo manager of size 1
		QCOMPARE(map.undoManager().undoRedoLimit(), 2);
		Map reloaded_map;
		reloaded_map.undoManager().setUndoRedoLimit(1);
		QCOMPARE(reloaded_map.undoManager().undoRedoLimit(), 1);
		
		QVERIFY(saveAndLoadMap(map, reloaded_map));
		QCOMPARE(reloaded_map.getNumObjects(), 1);
		QVERIFY(existsObject(reloaded_map, OBJECT_1));
		QVERIFY(!existsObject(reloaded_map, OBJECT_2));
		QVERIFY(!existsObject(reloaded_map, OBJECT_3));
		QVERIFY(!reloaded_map.undoManager().canUndo());
		QVERIFY(reloaded_map.undoManager().canRedo());
		QCOMPARE(reloaded_map.undoManager().undoStepCount(), 0);
		QCOMPARE(reloaded_map.undoManager().redoStepCount(), 1);
		
		QVERIFY(reloaded_map.undoManager().redo());
		QCOMPARE(reloaded_map.getNumObjects(), 2);
		QVERIFY(existsObject(reloaded_map, OBJECT_1));
		QVERIFY(existsObject(reloaded_map, OBJECT_2));
		QVERIFY(!existsObject(reloaded_map, OBJECT_3));
		QVERIFY(reloaded_map.undoManager().canUndo());
		QVERIFY(!reloaded_map.undoManager().canRedo());
		QCOMPARE(reloaded_map.undoManager().undoStepCount(), 1);
		QCOMPARE(reloaded_map.undoManager().redoStepCount(), 0);
		
		QVERIFY(!reloaded_map.undoManager().redo());
		QCOMPARE(reloaded_map.getNumObjects(), 2);
		QVERIFY(existsObject(reloaded_map, OBJECT_1));
		QVERIFY(existsObject(reloaded_map, OBJECT_2));
		QVERIFY(!existsObject(reloaded_map, OBJECT_3));
		QVERIFY(reloaded_map.undoManager().canUndo());
		QVERIFY(!reloaded_map.undoManager().canRedo());
		QCOMPARE(reloaded_map.undoManager().undoStepCount(), 1);
		QCOMPARE(reloaded_map.undoManager().redoStepCount(), 0);
	}
}
#endif

/*
 * We don't need a real GUI window.
 */
namespace {
	auto const Q_DECL_UNUSED qpa_selected = qputenv("QT_QPA_PLATFORM", "offscreen");  // clazy:exclude=non-pod-global-static
}


QTEST_MAIN(UndoManagerTest)
