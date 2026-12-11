#include "core/RandomForest.h"

#include <cmath>
#include <istream>
#include <locale>
#include <sstream>

namespace radar {

namespace {

constexpr const char* kHeader = "radar-forest,1";

std::vector<std::string> split(const std::string& line) {
    std::vector<std::string> fields;
    std::size_t from = 0;
    for (;;) {
        const std::size_t comma = line.find(',', from);
        fields.push_back(line.substr(from, comma - from));
        if (comma == std::string::npos) {
            return fields;
        }
        from = comma + 1;
    }
}

bool parseNumber(const std::string& text, double& value) {
    std::istringstream in(text);
    in.imbue(std::locale::classic());
    return static_cast<bool>(in >> std::noskipws >> value) &&
           in.peek() == std::istringstream::traits_type::eof() && std::isfinite(value);
}

bool parseIndex(const std::string& text, int& value) {
    double d = 0.0;
    if (!parseNumber(text, d) || d < 0.0 || d > 1e8 || d != std::floor(d)) {
        return false;
    }
    value = static_cast<int>(d);
    return true;
}

}  // namespace

std::optional<RandomForest> RandomForest::read(std::istream& in, std::string& error) {
    RandomForest f;
    std::string line;
    int lineNumber = 0;
    const auto next = [&](std::vector<std::string>& fields) {
        while (std::getline(in, line)) {
            ++lineNumber;
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            if (!line.empty() && line.front() != '#') {
                fields = split(line);
                return true;
            }
        }
        return false;
    };
    const auto fail = [&](const std::string& message) {
        error = lineNumber > 0 ? "line " + std::to_string(lineNumber) + ": " + message : message;
        return std::nullopt;
    };

    std::vector<std::string> fields;
    if (!next(fields) || line != kHeader) {
        return fail("not a random forest model of version 1");
    }
    if (!next(fields) || fields[0] != "features" || fields.size() < 2) {
        return fail("expected the feature names");
    }
    f.features_.assign(fields.begin() + 1, fields.end());
    if (!next(fields) || fields[0] != "classes" || fields.size() < 3) {
        return fail("expected at least two class names");
    }
    f.classes_.assign(fields.begin() + 1, fields.end());
    const std::size_t classCount = f.classes_.size();
    if (!next(fields) || fields[0] != "unknown_threshold" || fields.size() != 2 ||
        !parseNumber(fields[1], f.threshold_) || f.threshold_ < 0.0 || f.threshold_ > 1.0) {
        return fail("expected an unknown_threshold between 0 and 1");
    }

    while (next(fields)) {
        if (fields[0] == "end" && fields.size() == 1) {
            if (f.trees_.empty()) {
                return fail("the model has no trees");
            }
            return f;
        }
        int nodeCount = 0;
        if (fields[0] != "tree" || fields.size() != 2 || !parseIndex(fields[1], nodeCount) ||
            nodeCount < 1) {
            return fail("expected a tree");
        }
        Tree tree;
        for (int i = 0; i < nodeCount; ++i) {
            if (!next(fields)) {
                return fail("the model is incomplete");
            }
            Node node;
            if (fields[0] == "L" && fields.size() == classCount + 1) {
                node.leaf = tree.leafProbabilities.size() / classCount;
                double sum = 0.0;
                for (std::size_t c = 0; c < classCount; ++c) {
                    double p = 0.0;
                    if (!parseNumber(fields[c + 1], p) || p < 0.0) {
                        return fail("invalid leaf probability");
                    }
                    tree.leafProbabilities.push_back(p);
                    sum += p;
                }
                if (std::abs(sum - 1.0) > 1e-6) {
                    return fail("leaf probabilities do not add up to 1");
                }
            } else if (fields.size() == 4) {
                // Children always come after their parent, so every path ends.
                if (!parseIndex(fields[0], node.feature) ||
                    static_cast<std::size_t>(node.feature) >= f.features_.size() ||
                    !parseNumber(fields[1], node.threshold) || !parseIndex(fields[2], node.left) ||
                    !parseIndex(fields[3], node.right) || node.left <= i || node.right <= i ||
                    node.left >= nodeCount || node.right >= nodeCount) {
                    return fail("invalid split node");
                }
            } else {
                return fail("invalid node");
            }
            tree.nodes.push_back(node);
        }
        f.trees_.push_back(std::move(tree));
    }
    return fail("the model is incomplete: its end is missing");
}

std::vector<double> RandomForest::predict(const std::vector<double>& x) const {
    const std::size_t classCount = classes_.size();
    std::vector<double> sum(classCount, 0.0);
    if (x.size() != features_.size()) {
        return sum;
    }
    for (const Tree& tree : trees_) {
        std::size_t i = 0;
        while (tree.nodes[i].feature >= 0) {
            const Node& n = tree.nodes[i];
            const auto value = static_cast<float>(x[static_cast<std::size_t>(n.feature)]);
            i = static_cast<std::size_t>(static_cast<double>(value) <= n.threshold ? n.left
                                                                                   : n.right);
        }
        const std::size_t leaf = tree.nodes[i].leaf * classCount;
        for (std::size_t c = 0; c < classCount; ++c) {
            sum[c] += tree.leafProbabilities[leaf + c];
        }
    }
    for (double& p : sum) {
        p /= static_cast<double>(trees_.size());
    }
    return sum;
}

}  // namespace radar
