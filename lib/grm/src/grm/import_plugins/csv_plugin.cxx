
#include <cmath>
#include <cstdio>
#include <fstream>
#include <list>
#include <sstream>
#include <algorithm>
#include <map>
#include <iostream>
#include <clocale>

#include <time.h>

#include "csv_plugin.hxx"
#include "grm/import_int.hxx"
#include "grm/error.h"
#include "grm/utilcpp_int.hxx"


static char detectDelimiter(const std::string &line)
{
  std::vector<char> candidates = {',', ';', '|', '\t', ' '};
  unsigned int max_occurences = 0;
  char best = candidates[0];

  for (char c : candidates)
    {
      auto occurences = std::count(line.begin(), line.end(), c);
      if (occurences > max_occurences)
        {
          max_occurences = occurences;
          best = c;
        }
    }
  return best;
}

/* Characters that separate labels or start a comment. Inside of quotes they are replaced by control characters. */
static const std::string SPECIAL_LABEL_CHARS = " \t,;|#";
static const char QUOTED_LABEL_MARK = '\x01';
static const char FIRST_SPECIAL_LABEL_MARK = '\x02';

/*!
 * Protect quoted labels, so that the line can be split at its delimiters. The quotes are removed.
 *
 * \param[in] line The line with the labels.
 * \return The line in which each quoted label is a single token. Use `restoreLabel` to get the original text of a
 * token.
 */
static std::string protectQuotedLabels(const std::string &line)
{
  std::string result;
  bool at_token_start = true;

  for (size_t i = 0; i < line.size(); ++i)
    {
      size_t end;
      if (line[i] == '"' && at_token_start && (end = line.find('"', i + 1)) != std::string::npos)
        {
          result += QUOTED_LABEL_MARK;
          for (++i; i < end; ++i)
            {
              auto pos = SPECIAL_LABEL_CHARS.find(line[i]);
              result += pos == std::string::npos ? line[i] : static_cast<char>(FIRST_SPECIAL_LABEL_MARK + pos);
            }
          at_token_start = false;
          continue;
        }
      result += line[i];
      at_token_start = SPECIAL_LABEL_CHARS.find(line[i]) != std::string::npos;
    }
  return result;
}

static std::string restoreLabel(const std::string &token)
{
  std::string label;
  auto start = token.find(QUOTED_LABEL_MARK);

  if (start == std::string::npos) return token;
  for (size_t i = start + 1; i < token.size(); ++i)
    {
      auto pos = static_cast<size_t>(static_cast<unsigned char>(token[i])) - FIRST_SPECIAL_LABEL_MARK;
      label += pos < SPECIAL_LABEL_CHARS.size() ? SPECIAL_LABEL_CHARS[pos] : token[i];
    }
  return label;
}

std::string CsvSource::normalizeLine(const std::string &str)
{
  std::string s, item;
  std::istringstream ss(str);

  s = "";
  while (ss >> item)
    {
      if (item[0] == '#') break;
      if (!s.empty()) s += '\t';
      s += item;
    }
  return s;
}

grm_error_t CsvSource::readDataFile(const std::string &path, std::vector<std::vector<std::vector<double>>> &data,
                                    std::vector<int> &x_data, std::vector<int> &y_data, std::vector<int> &error_data,
                                    std::vector<std::string> &labels, grm_args_t *args, const char *colms,
                                    const char *x_colms, const char *y_colms, const char *e_colms, PlotRange *ranges,
                                    grm_special_axis_series_t *special_axis_series, InputFlags &input_flags,
                                    std::vector<int> &timestamps, double **special_data_grid)
{
  std::string line;
  std::string token;
  std::ifstream file_path(path);
  std::istream &cin_path = std::cin;
  std::list<int> columns, x_columns, y_columns, e_columns;
  bool depth_change = true;
  bool legend_line = input_flags.force_legend_line;
  bool skip_legend_line = false;
  int depth = 0, max_col = -1;
  int linecount = 0;
  grm_error_t error = GRM_ERROR_NONE;

  /* read the columns from the colms string also converts slicing into numbers */
  if ((error = parseColumns(&columns, colms)) != GRM_ERROR_NONE) return error;
  if (!columns.empty()) ranges->ymin = *columns.begin();
  /* read the columns from the x_colms, y_colms and e_colms string also converts slicing into numbers */
  if ((error = parseColumns(&x_columns, x_colms)) != GRM_ERROR_NONE) return error;
  if ((error = parseColumns(&y_columns, y_colms)) != GRM_ERROR_NONE) return error;
  if ((error = parseColumns(&e_columns, e_colms)) != GRM_ERROR_NONE) return error;

  std::istream &file = (path == "-") ? cin_path : file_path;
  /* read the lines from the file */
  while (getline(file, line))
    {
      if (input_flags.skip_lines > 0)
        {
          input_flags.skip_lines--;
          continue;
        }
      std::istringstream iss(line, std::istringstream::in);
      linecount += 1;
      /* the line defines a grm container parameter */
      if (line[0] == '#')
        {
          std::string key, value, tmp_value;
          std::stringstream ss(line);

          /* read the key-value pairs from the file and redirect them to grm if possible */
          std::getline(ss, token);
          size_t pos = token.find("#");
          token = token.substr(pos + 1, token.size() - 1);
          pos = token.find(":");
          if (pos != std::string::npos)
            {
              key = trim(token.substr(0, pos));
              tmp_value = token.substr(pos + 1, token.size() - 1);
              if (key != "legend") tmp_value = trim(tmp_value);
              if (key == "error")
                {
                  std::size_t found = tmp_value.find_first_of(":{}");
                  while (found != std::string::npos)
                    {
                      std::string tmp = std::string(trim(tmp_value.substr(0, found)));
                      tmp_value =
                          tmp + tmp_value[found] + std::string(trim(tmp_value.substr(found + 1, token.size() - 1)));
                      found = tmp_value.find_first_of(":{}", tmp.size() + 1);
                    }
                }
            }

          /* if there are multiple values seperated with a ',' read and trim those to create the commandline value */
          std::stringstream sv(tmp_value);
          for (size_t col = 0; std::getline(sv, token, ',') && token.length(); col++)
            {
              if (col == 0)
                {
                  value = trim(token);
                }
              else
                {
                  value += "," + std::string(trim(token));
                }
            }

          if (x_columns.empty() && key == "x_columns")
            {
              if ((error = parseColumns(&x_columns, value.c_str())) != GRM_ERROR_NONE) return error;
            }
          else if (y_columns.empty() && key == "y_columns")
            {
              if ((error = parseColumns(&y_columns, value.c_str())) != GRM_ERROR_NONE) return error;
            }
          else if (e_columns.empty() && key == "error_columns")
            {
              if ((error = parseColumns(&e_columns, value.c_str())) != GRM_ERROR_NONE) return error;
            }
          else if (columns.empty() && key == "columns")
            {
              if ((error = parseColumns(&columns, colms)) != GRM_ERROR_NONE) return error;
            }
          else if (key == "legend")
            {
              std::istringstream line_ss(protectQuotedLabels(tmp_value));
              if (key == "legend" && !input_flags.force_legend_line) skip_legend_line = true;

              for (size_t col = 0; std::getline(line_ss, token, ','); col++)
                {
                  labels.push_back(restoreLabel(token));
                }
            }
          else if (args != nullptr)
            {
              /* use key + ":" + value to create a token which is similar to a commandline key:value pair */
              singleTokenConverter(key + ":" + value, args, ranges, special_axis_series, input_flags, linecount);
            }
        }
      else /* the line contains the labels for the plot */
        {
          auto normalized_line = normalizeLine(protectQuotedLabels(line));
          auto delim = detectDelimiter(normalized_line);
          std::istringstream line_ss(normalized_line);
          size_t col;
          if (skip_legend_line)
            break;
          else
            labels.clear();
          for (col = 0; std::getline(line_ss, token, delim) && token.length(); col++)
            {
              if (!legend_line && isNumber(token) && !input_flags.use_bins) continue;
              if (std::find(columns.begin(), columns.end(), col + 1) != columns.end() || columns.empty())
                {
                  labels.push_back(restoreLabel(token));
                  legend_line = true;
                }
            }
          // special case for file which contains xyz molecule information
          if (legend_line && (col == 4 || col == 7 || col == 10) && isNumber(labels[1]))
            {
              legend_line = false;
              input_flags.xyz_molecule_file = true;
            }
          break;
        }
    }

  // Save locale setting
  const std::string old_locale = std::setlocale(LC_NUMERIC, nullptr);
  std::setlocale(LC_NUMERIC, "C");

  if (!legend_line) --linecount;

  /* read the numeric data for the plot */
  int skipped = 0;
  // Skip the first line read if the current `line` is not a legend line -> it already contains data
  bool skip_first_getline = !legend_line;
  char delim = '\0';
  for (size_t row = 0; skip_first_getline ? true : static_cast<bool>(std::getline(file, line)); row++)
    {
      skip_first_getline = false;
      if (input_flags.skip_lines > 0)
        {
          input_flags.skip_lines--;
          continue;
        }
      auto normalized_line = normalizeLine(line);
      std::istringstream line_ss(normalized_line);
      int cnt = 0, start_with_nan = 0;
      size_t col;
      if (line.empty())
        {
          if (!input_flags.ignore_blank_lines && row != 0)
            {
              depth += 1;
              depth_change = true;
            }
          if (row == 0) skipped = 1;
          continue;
        }
      if (delim == '\0') delim = detectDelimiter(normalized_line);
      if (std::find(line.begin(), line.end(), ',') != line.end())
        {
          delim = ',';
          std::string tmp = ",";
          if (startsWith(trim(line), tmp)) start_with_nan = 1;
        }
      for (col = 0; std::getline(line_ss, token, delim) && (token.length() || start_with_nan); col++)
        {
          if ((!columns.empty() && std::find(columns.begin(), columns.end(), col + 1) != columns.end()) ||
              (columns.empty() && labels.empty() && (!input_flags.use_bins || col > 0)) ||
              (columns.empty() && (!input_flags.use_bins || col > 0)))
            {
              struct tm timestamp_tm;
              // case for molecule data
              if (col == 0 &&
                  ((!isNumber(token) && !parseIso8601WithoutTimezone(token, timestamp_tm) && token != "NAN") ||
                   (isIntNumber(token) && input_flags.xyz_molecule_file)))
                {
                  input_flags.xyz_molecule_file = true;
                  labels.push_back(token); // extract molecule name or number into labels
                  // make sure to ignore any of these user entries in molecule case
                  if (!x_columns.empty()) x_columns.clear();
                  if (!y_columns.empty()) y_columns.clear();
                  if (!e_columns.empty()) e_columns.clear();
                  if (row - skipped == 0) data.emplace_back(std::vector<std::vector<double>>());
                  continue;
                }

              if ((row - skipped == 0 &&
                   (col == input_flags.use_bins || (!columns.empty() && col + 1 == columns.front()))) ||
                  (depth_change && (col == input_flags.use_bins || (!columns.empty() && col + 1 == columns.front()))) ||
                  (start_with_nan && (col == input_flags.use_bins || (!columns.empty() && col + 1 == columns.front()))))
                {
                  data.emplace_back(std::vector<std::vector<double>>());
                }
              if (depth_change) data[depth].emplace_back(std::vector<double>());
              if (max_col != -1 && max_col < (int)cnt + 1)
                {
                  fprintf(stderr, "Line %i has a different number of columns (%i) than previous lines (%i)\n",
                          (int)row + linecount + 1, cnt + 1, max_col);
                  return GRM_ERROR_PLOT_MISSING_DATA;
                }
              try
                {
                  trim(token);
                  token.erase(std::remove(token.begin(), token.end(), '\t'), token.end());
                  if (token.empty() && delim == ',')
                    {
                      data[depth][cnt].push_back(NAN);
                    }
                  else
                    {
                      if (parseIso8601WithoutTimezone(token, timestamp_tm))
                        {
                          data[depth][cnt].push_back((int)mktime(&timestamp_tm));
                          timestamps.emplace_back(col);
                          x_columns.emplace_back(col + 1);
                        }
                      else
                        {
                          try
                            {
                              data[depth][cnt].push_back(std::stod(token));
                            }
                          catch (const std::out_of_range e)
                            {
                              fprintf(stderr,
                                      "Invalid entry found. Check ur data if there are more than 1 delimiter or if "
                                      "there is another mistake inside of the file. Row:%lu, detected value:\"%s\"\n",
                                      row + linecount + 1, token.c_str());
                              return GRM_ERROR_PLOT_MISSING_DATA;
                            }
                          if (!timestamps.empty()) y_columns.emplace_back(col + 1);
                        }
                    }
                }
              catch (std::invalid_argument &e)
                {
                  fprintf(stderr, "Invalid number in line %zu, column %zu (%s)\n", row + linecount + 1, col + 1,
                          token.c_str());
                  return GRM_ERROR_PARSE_DOUBLE;
                }
              if (row - skipped == 0 && !x_columns.empty() &&
                  std::find(x_columns.begin(), x_columns.end(), col + 1) != x_columns.end())
                x_data.emplace_back(cnt + 1);
              if (row - skipped == 0 && !y_columns.empty() &&
                  std::find(y_columns.begin(), y_columns.end(), col + 1) != y_columns.end())
                y_data.emplace_back(cnt + 1);
              if (row - skipped == 0 && !e_columns.empty() &&
                  std::find(e_columns.begin(), e_columns.end(), col + 1) != e_columns.end())
                error_data.emplace_back(cnt + 1);
              cnt += 1;
            }
          else if (input_flags.use_bins && col == 0)
            {
              try
                {
                  if (row - skipped == 0)
                    {
                      ranges->ymin = std::stod(token);
                    }
                  else
                    {
                      ranges->ymax = std::stod(token); // not the best way to get ymax but the number of rows is unknown
                    }
                }
              catch (std::invalid_argument &e)
                {
                  fprintf(stderr,
                          "Invalid argument for y_range parameter (%s) while using option use_bins in line %i\n",
                          labels[0].c_str(), (int)row + linecount + 1);
                }
            }
        }
      depth_change = false;
      if (max_col == -1)
        {
          max_col = (int)col;
        }
      else if (max_col != (int)col)
        {
          fprintf(stderr, "Line %i has a different number of columns (%i) than previous lines (%i)\n",
                  (int)row + linecount + 1, (int)col, max_col);
          return GRM_ERROR_PLOT_MISSING_DATA;
        }
    }
  // Restore locale setting
  std::setlocale(LC_NUMERIC, old_locale.c_str());
  return GRM_ERROR_NONE;
}

DataSource *CsvPlugin::getDataSourceFromFile(const std::string &path) const
{
  return new CsvSource;
}

const Plugin::ApiVersion CsvPlugin::apiVersion() const
{
  return ApiVersion{1, 0};
}

#ifdef __EMSCRIPTEN__
extern "C" void *CsvAllocPlugin()
#else
extern "C" void *allocPlugin()
#endif
{
  return new CsvPlugin;
}
#ifdef __EMSCRIPTEN__
extern "C" void CsvDeallocPlugin(void *p)
#else
extern "C" void deallocPlugin(void *p)
#endif
{
  auto d = static_cast<Plugin *>(p);
  delete d;
}
