// Sample database browser: folder, search, list of the samples (duration,
// thumbnail), < > to step through them. Selecting a row loads the sample.
#pragma once

#include "ui/GranuUi.h"

namespace gui
{

class SampleBrowser : public juce::Component, private juce::ListBoxModel
{
public:
  explicit SampleBrowser(UiContext& u);
  ~SampleBrowser() override;
  void resized() override;
  void paint(juce::Graphics&) override;
  void refresh(); // editor timer
  void step(int delta);

private:
  int getNumRows() override { return int(rows.size()); }
  void paintListBoxItem(int row, juce::Graphics&, int w, int h, bool selected) override;
  void selectedRowsChanged(int lastRowSelected) override;
  void rebuildRows();
  void selectCurrent();
  void chooseFolder();

  UiContext& ui;
  juce::ListBox list{"samples", this};
  juce::TextEditor search;
  juce::TextButton folderBtn{"FOLDER"}, prevBtn{"<"}, nextBtn{">"};
  std::unique_ptr<juce::FileChooser> chooser;
  std::vector<int> rows; // library indices shown (search filter)
  int shownVersion = -1, shownSample = -1;
  bool selecting = false;
  juce::Rectangle<int> folderArea, statusArea;
};

} // namespace gui
