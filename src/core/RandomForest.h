#pragma once

#include <cstddef>
#include <iosfwd>
#include <optional>
#include <string>
#include <vector>

namespace radar {

// A trained random forest classifier, evaluated without any ML library.
//
// The model is trained in Python (scikit-learn, ml/train.py) and written in a
// small text format; see docs/CLASSIFICATION.md. The same forest is also
// exported to ONNX, and ml/train.py checks that both give the same
// probabilities.
//
// Prediction follows scikit-learn exactly: each feature is compared as a
// 32-bit float (scikit-learn converts its input to float32), x <= threshold
// goes left, and the class probabilities of the reached leaves are averaged.
class RandomForest {
public:
    // Returns std::nullopt and sets `error` if the text is not a valid model.
    static std::optional<RandomForest> read(std::istream& in, std::string& error);

    const std::vector<std::string>& featureNames() const { return features_; }
    const std::vector<std::string>& classNames() const { return classes_; }
    // Below this probability the result should be reported as unknown.
    double unknownThreshold() const { return threshold_; }
    std::size_t treeCount() const { return trees_.size(); }

    // Class probabilities, in the order of classNames(). `x` must hold one
    // value per feature, in the order of featureNames().
    std::vector<double> predict(const std::vector<double>& x) const;

private:
    struct Node {
        int feature{-1};  // -1 for a leaf
        double threshold{0.0};
        int left{0};
        int right{0};
        std::size_t leaf{0};  // index of the leaf's probabilities
    };
    struct Tree {
        std::vector<Node> nodes;
        std::vector<double> leafProbabilities;  // classCount values per leaf
    };

    std::vector<std::string> features_;
    std::vector<std::string> classes_;
    double threshold_{0.5};
    std::vector<Tree> trees_;
};

}  // namespace radar
